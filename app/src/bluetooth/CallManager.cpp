#include "bluetooth/CallManager.h"

#include "core/AppSettings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QSaveFile>
#include <QSet>
#include <QSocketNotifier>

#include <algorithm>
#include <functional>
#include <memory>

#ifdef RHU_HAVE_BLUEZ
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

constexpr int kMaxRxBuffer = 64 * 1024;
constexpr qint64 kMaxVcardBytes = 4 * 1024 * 1024;

// CSV-Zerleger für AT-Antworten (+CLIP) mit Beachtung von Anführungszeichen
QList<QPair<QString, bool>> splitAtFields(const QString &payload)
{
    QList<QPair<QString, bool>> out;
    QString cur;
    bool inQuotes = false;
    bool wasQuoted = false;
    for (int i = 0; i < payload.size(); ++i) {
        const QChar c = payload.at(i);
        if (c == QLatin1Char('"')) {
            inQuotes = !inQuotes;
            wasQuoted = true;
        } else if (c == QLatin1Char(',') && !inQuotes) {
            out.append({cur.trimmed(), wasQuoted});
            cur.clear();
            wasQuoted = false;
        } else {
            cur.append(c);
        }
    }
    out.append({cur.trimmed(), wasQuoted});
    return out;
}

// Nummernvergleich: nur Ziffern, die letzten 9 (Vorwahl-/Länderformat egal)
QString numberKey(const QString &number)
{
    QString digits;
    for (const QChar c : number)
        if (c.isDigit())
            digits.append(c);
    return digits.right(9);
}

QString digitsOnly(const QString &number)
{
    QString digits;
    for (const QChar c : number)
        if (c.isDigit())
            digits.append(c);
    return digits;
}

QString sanitizeDialNumber(const QString &number)
{
    QString out;
    out.reserve(number.size());
    for (const QChar c : number) {
        if (c.isDigit() || c == QLatin1Char('*') || c == QLatin1Char('#')
            || (c == QLatin1Char('+') && out.isEmpty())) {
            out.append(c);
        }
    }
    return out;
}

QString decodeQuotedPrintable(const QString &raw)
{
    QByteArray out;
    const QByteArray in = raw.toLatin1();
    out.reserve(in.size());
    for (int i = 0; i < in.size(); ++i) {
        if (in[i] == '=' && i + 2 < in.size()) {
            bool ok = false;
            const int byte = in.mid(i + 1, 2).toInt(&ok, 16);
            if (ok) {
                out.append(char(byte));
                i += 2;
                continue;
            }
        }
        out.append(in[i]);
    }
    return QString::fromUtf8(out);
}

QString decodeVcardValue(const QString &header, const QString &raw)
{
    QString v = header.contains(QLatin1String("QUOTED-PRINTABLE"), Qt::CaseInsensitive)
                    ? decodeQuotedPrintable(raw)
                    : raw;
    v.replace(QStringLiteral("\\,"), QStringLiteral(","))
        .replace(QStringLiteral("\\;"), QStringLiteral(";"))
        .replace(QStringLiteral("\\n"), QStringLiteral(" "))
        .replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
    return v.trimmed();
}

QString formatCallTime(const QString &raw)
{
    const QString cleaned = raw.trimmed().left(15);
    const QDateTime dt = QDateTime::fromString(cleaned, QStringLiteral("yyyyMMdd'T'HHmmss"));
    if (!dt.isValid())
        return QString();
    const QDate today = QDate::currentDate();
    if (dt.date() == today)
        return QStringLiteral("Heute, ") + dt.toString(QStringLiteral("HH:mm"));
    if (dt.date() == today.addDays(-1))
        return QStringLiteral("Gestern, ") + dt.toString(QStringLiteral("HH:mm"));
    return dt.toString(QStringLiteral("dd.MM., HH:mm"));
}

#ifdef RHU_HAVE_BLUEZ
const QString kBlueAlsa = QStringLiteral("org.bluealsa");
const QString kBlueAlsaRoot = QStringLiteral("/org/bluealsa");
const QString kRfcommIf = QStringLiteral("org.bluealsa.RFCOMM1");
const QString kObex = QStringLiteral("org.bluez.obex");
const QString kPropsIf = QStringLiteral("org.freedesktop.DBus.Properties");

using PropertyMap = QMap<QString, QVariantMap>;
using ManagedObjects = QMap<QDBusObjectPath, PropertyMap>;

QDBusConnection obexBus()
{
    // dieselbe Verbindung wie BluetoothManager (Albumbilder), siehe /etc/init.d/S43obex
    const QString name = QStringLiteral("ralliart-obex");
    QDBusConnection c(name);
    if (!c.isConnected()) {
        QDBusConnection::disconnectFromBus(name);
        c = QDBusConnection::connectToBus(QStringLiteral("unix:path=/run/ralliart/dbus-session"), name);
    }
    return c;
}

// ---- Sprachverbindung (SCO) zum Handy trennen ---------------------------------
// Rohes HCI: Verbindungsliste holen, SCO/eSCO-Verbindungen zur Adresse trennen.
// (Strukturen wie in <bluetooth/hci.h>; die App läuft als root.)
constexpr int kAfBluetooth = 31;
constexpr int kBtProtoHci = 1;
struct HciConnInfo {
    uint16_t handle;
    uint8_t bdaddr[6];
    uint8_t type;   // 0 = SCO, 1 = ACL, 2 = eSCO
    uint8_t out;
    uint16_t state;
    uint32_t linkMode;
};
struct HciConnListReq {
    uint16_t devId;
    uint16_t connNum;
    HciConnInfo info[10];
};
struct SockaddrHci {
    sa_family_t family;
    uint16_t dev;
    uint16_t channel;
};
constexpr unsigned long kHciGetConnList = _IOR('H', 212, int);

bool dropSco(const QString &address)
{
    uint8_t want[6];
    const QStringList parts = address.split(QLatin1Char(':'));
    if (parts.size() != 6)
        return false;
    for (int i = 0; i < 6; ++i)
        want[5 - i] = uint8_t(parts[i].toUInt(nullptr, 16));   // bdaddr ist umgekehrt gespeichert

    const int sock = ::socket(kAfBluetooth, SOCK_RAW | SOCK_CLOEXEC, kBtProtoHci);
    if (sock < 0)
        return false;
    HciConnListReq req {};
    req.devId = 0;
    req.connNum = 10;
    bool dropped = false;
    if (::ioctl(sock, kHciGetConnList, &req) == 0) {
        SockaddrHci addr {};
        addr.family = kAfBluetooth;
        addr.dev = 0;
        addr.channel = 0;
        if (::bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
            for (int i = 0; i < req.connNum && i < 10; ++i) {
                const HciConnInfo &c = req.info[i];
                if ((c.type != 0 && c.type != 2) || std::memcmp(c.bdaddr, want, 6) != 0)
                    continue;
                // HCI_Disconnect (OGF 0x01, OCF 0x0006), Grund 0x13 = vom Nutzer beendet
                const uint8_t cmd[] = {0x01, 0x06, 0x04, 3, uint8_t(c.handle & 0xff), uint8_t(c.handle >> 8), 0x13};
                if (::write(sock, cmd, sizeof(cmd)) == ssize_t(sizeof(cmd)))
                    dropped = true;
            }
        }
    }
    ::close(sock);
    return dropped;
}
#endif

} // namespace

CallManager::CallManager(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_audioOnPhone = m_settings->property("callAudioOnPhone").toBool();
    connect(m_settings, &AppSettings::changed, this, [this] {
        const bool want = m_settings->property("callAudioOnPhone").toBool();
        if (want != m_audioOnPhone)
            setAudioOnPhone(want);
    });

    m_durationTimer.setInterval(1000);
    connect(&m_durationTimer, &QTimer::timeout, this, &CallManager::durationChanged);
    m_pollTimer.setInterval(2000);
    connect(&m_pollTimer, &QTimer::timeout, this, &CallManager::requestCallList);
    m_clccDebounce.setSingleShot(true);
    m_clccDebounce.setInterval(200);
    connect(&m_clccDebounce, &QTimer::timeout, this, &CallManager::requestCallList);
    m_clccTimer.setSingleShot(true);
    m_clccTimer.setInterval(3000);
    connect(&m_clccTimer, &QTimer::timeout, this, [this] {
        m_clccPending = false;
        m_atCurrent.clear();
        pumpAtQueue();
    });
    m_audioTimer.setInterval(600);
    connect(&m_audioTimer, &QTimer::timeout, this, &CallManager::enforceAudioRoute);
    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(500);
    connect(&m_rescanTimer, &QTimer::timeout, this, &CallManager::scan);

    if (qEnvironmentVariableIntValue("RHU_CALL_DEMO") == 1) {
        startDemo();
        return;
    }

#ifdef RHU_HAVE_BLUEZ
    qDBusRegisterMetaType<PropertyMap>();
    qDBusRegisterMetaType<ManagedObjects>();
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kBlueAlsa, kBlueAlsaRoot, QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                QStringLiteral("InterfacesAdded"), this, SLOT(onInterfacesChanged()));
    bus.connect(kBlueAlsa, kBlueAlsaRoot, QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                QStringLiteral("InterfacesRemoved"), this, SLOT(onInterfacesChanged()));
    // bluealsa startet evtl. nach der App
    m_rescanTimer.start(2000);
#endif
}

CallManager::~CallManager()
{
    closeRfcomm();
    finishPbap();
}

int CallManager::duration() const
{
    return m_activeSince.isValid() ? int(m_activeSince.elapsed() / 1000) : 0;
}

void CallManager::onInterfacesChanged()
{
    m_rescanTimer.start();
}

// ---- RFCOMM finden und öffnen --------------------------------------------------
void CallManager::scan()
{
#ifdef RHU_HAVE_BLUEZ
    QDBusMessage call = QDBusMessage::createMethodCall(kBlueAlsa, kBlueAlsaRoot,
                                                       QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                       QStringLiteral("GetManagedObjects"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<ManagedObjects> reply = *watcher;
        if (reply.isError()) {
            if (m_fd < 0)
                m_rescanTimer.start(5000);   // bluealsa noch nicht da
            return;
        }
        QString path, address;
        const ManagedObjects objects = reply.value();
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (!it->contains(kRfcommIf))
                continue;
            if (it->value(kRfcommIf).value(QStringLiteral("Transport")).toString() != QLatin1String("HFP-HF"))
                continue;
            path = it.key().path();
            // .../dev_XX_XX_XX_XX_XX_XX/rfcomm
            address = path.section(QLatin1Char('/'), -2, -2).mid(4).replace(QLatin1Char('_'), QLatin1Char(':'));
            break;
        }
        if ((path == m_rfcommPath && m_fd >= 0) || (!path.isEmpty() && path == m_openingPath))
            return;
        closeRfcomm();
        if (!path.isEmpty())
            openRfcomm(path, address);
    });
#endif
}

void CallManager::openRfcomm(const QString &path, const QString &address)
{
#ifdef RHU_HAVE_BLUEZ
    if (m_openingPath == path)
        return;
    m_openingPath = path;
    QDBusMessage msg = QDBusMessage::createMethodCall(kBlueAlsa, path, kRfcommIf, QStringLiteral("Open"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, path, address] {
        watcher->deleteLater();
        if (m_openingPath == path)
            m_openingPath.clear();
        QDBusPendingReply<QDBusUnixFileDescriptor> reply = *watcher;
        if (reply.isError()) {
            qWarning("Telefon: RFCOMM nicht verfügbar: %s", qPrintable(reply.error().message()));
            return;
        }
        const QDBusUnixFileDescriptor fd = reply.value();
        if (!fd.isValid())
            return;
        const int dupFd = ::fcntl(fd.fileDescriptor(), F_DUPFD_CLOEXEC, 0);
        if (dupFd < 0)
            return;
        closeRfcomm();
        m_fd = dupFd;
        m_rfcommPath = path;
        m_address = address;
        m_phoneName = address;
        m_buffer.clear();
        m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, &CallManager::onReadable);

        // Name des Handys asynchron aus BlueZ laden
        QDBusMessage get = QDBusMessage::createMethodCall(
            QStringLiteral("org.bluez"),
            QStringLiteral("/org/bluez/hci0/dev_") + QString(address).replace(QLatin1Char(':'), QLatin1Char('_')),
            kPropsIf, QStringLiteral("Get"));
        get << QStringLiteral("org.bluez.Device1") << QStringLiteral("Alias");
        auto *aliasWatcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(get, 2000), this);
        connect(aliasWatcher, &QDBusPendingCallWatcher::finished, this, [this, aliasWatcher, address] {
            aliasWatcher->deleteLater();
            QDBusPendingReply<QDBusVariant> aliasReply = *aliasWatcher;
            if (!aliasReply.isError() && m_address == address) {
                const QString alias = aliasReply.value().variant().toString();
                if (!alias.isEmpty() && alias != m_phoneName) {
                    m_phoneName = alias;
                    emit changed();
                }
            }
        });

        qInfo("Telefon: Freisprechen mit %s", qPrintable(address));
        sendAt("AT+CLIP=1");   // Rufnummer bei RING mitsenden
        requestCallList();     // läuft schon ein Gespräch?
        loadPhonebookCache(address);
        QTimer::singleShot(3000, this, [this, address] {
            if (m_address == address)
                fetchPhonebook(address);
        });
        emit changed();
    });
#else
    Q_UNUSED(path) Q_UNUSED(address)
#endif
}

void CallManager::closeRfcomm()
{
#ifdef RHU_HAVE_BLUEZ
    if (m_notifier) {
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
        qInfo("Telefon: Freisprechen getrennt");
    }
#endif
    m_clccTimer.stop();
    m_atQueue.clear();
    m_atCurrent.clear();
    m_clcc.clear();
    m_buffer.clear();
    m_rfcommPath.clear();
    m_address.clear();
    m_phoneName.clear();
    m_clccPending = false;
    if (!m_demo && m_state != QLatin1String("idle"))
        setState(QStringLiteral("idle"), QString(), QString());
    emit changed();
}

// ---- AT-Befehle -------------------------------------------------------------------
void CallManager::sendAt(const QByteArray &cmd)
{
#ifdef RHU_HAVE_BLUEZ
    if (m_fd < 0 || cmd.isEmpty())
        return;
    if (cmd == "AT+CLCC" && (m_atCurrent == "AT+CLCC" || m_atQueue.contains("AT+CLCC")))
        return;
    m_atQueue.append(cmd);
    pumpAtQueue();
#else
    Q_UNUSED(cmd)
#endif
}

void CallManager::pumpAtQueue()
{
#ifdef RHU_HAVE_BLUEZ
    if (m_fd < 0 || !m_atCurrent.isEmpty() || m_atQueue.isEmpty())
        return;
    m_atCurrent = m_atQueue.takeFirst();
    if (m_atCurrent == "AT+CLCC") {
        m_clcc.clear();
        m_clccPending = true;
    }
    if (!writeAtRaw(m_atCurrent)) {
        m_atCurrent.clear();
        m_clccPending = false;
        return;
    }
    m_clccTimer.start();
#endif
}

bool CallManager::writeAtRaw(const QByteArray &cmd)
{
#ifdef RHU_HAVE_BLUEZ
    if (m_fd < 0)
        return false;
    const QByteArray line = cmd + '\r';
    const char *ptr = line.constData();
    size_t remaining = size_t(line.size());
    while (remaining > 0) {
        const ssize_t written = ::write(m_fd, ptr, remaining);
        if (written < 0) {
            if (errno == EINTR)
                continue;
            qWarning("Telefon: Senden fehlgeschlagen: %s", std::strerror(errno));
            closeRfcomm();
            m_rescanTimer.start(1000);
            return false;
        }
        if (written == 0) {
            closeRfcomm();
            m_rescanTimer.start(1000);
            return false;
        }
        ptr += written;
        remaining -= size_t(written);
    }
    return true;
#else
    Q_UNUSED(cmd)
    return false;
#endif
}

void CallManager::onReadable()
{
#ifdef RHU_HAVE_BLUEZ
    if (m_fd < 0)
        return;
    char buf[512];
    const ssize_t n = ::read(m_fd, buf, sizeof(buf));
    if (n < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
            return;
        closeRfcomm();
        m_rescanTimer.start(1000);
        return;
    }
    if (n == 0) {
        closeRfcomm();
        m_rescanTimer.start(1000);
        return;
    }
    if (m_buffer.size() + int(n) > kMaxRxBuffer) {
        qWarning("Telefon: RFCOMM-Empfangspuffer überlaufen, trenne Verbindung");
        closeRfcomm();
        m_rescanTimer.start(1000);
        return;
    }
    m_buffer.append(buf, int(n));
    int pos;
    while (m_fd >= 0 && ((pos = m_buffer.indexOf('\n')) >= 0 || (pos = m_buffer.indexOf('\r')) >= 0)) {
        const QString line = QString::fromUtf8(m_buffer.left(pos)).trimmed();
        m_buffer.remove(0, pos + 1);
        if (!line.isEmpty())
            handleLine(line);
    }
#endif
}

void CallManager::handleLine(const QString &line)
{
    if (line == QLatin1String("RING") || line.startsWith(QLatin1String("+CIEV:"))) {
        m_clccDebounce.start();
    } else if (line.startsWith(QLatin1String("+CLIP:"))) {
        // +CLIP: "nummer",typ[,"sub",satype[,"alpha"[,validity]]]
        const auto fields = splitAtFields(line.mid(6));
        const QString num = fields.isEmpty() ? QString() : fields[0].first;
        // Standard-Index 4 (<alpha>); manche Handys senden <alpha> als 4. Feld (Index 3) in Anführungszeichen
        QString alpha;
        if (fields.size() >= 5 && !fields[4].first.isEmpty())
            alpha = fields[4].first;
        else if (fields.size() == 4 && fields[3].second && !fields[3].first.isEmpty())
            alpha = fields[3].first;
        if (!alpha.isEmpty())
            m_clipName = alpha;
        if (!num.isEmpty() && m_state == QLatin1String("incoming") && m_number.isEmpty())
            setState(m_state, num, m_clipName);
        m_clccDebounce.start();
    } else if (line.startsWith(QLatin1String("+CLCC:"))) {
        // +CLCC: idx,dir,stat,mode,mpty[,"nummer",typ]
        QString v = line.mid(6).trimmed();
        QStringList parts = v.split(QLatin1Char(','));
        for (QString &p : parts)
            p = p.trimmed().remove(QLatin1Char('"'));
        if (m_clccPending)
            m_clcc << parts;
    } else if (line == QLatin1String("OK") || line == QLatin1String("ERROR") || line.startsWith(QLatin1String("+CME ERROR"))) {
        m_clccTimer.stop();
        const bool wasClcc = m_clccPending;
        m_clccPending = false;
        m_atCurrent.clear();
        if (wasClcc && line == QLatin1String("OK"))
            applyCallList();
        pumpAtQueue();
    }
}

void CallManager::requestCallList()
{
    if (m_demo || m_fd < 0)
        return;
    sendAt("AT+CLCC");
}

void CallManager::applyCallList()
{
    // Wichtigster Anruf: eingehend/wartend > aktiv > wählt/klingelt > gehalten
    static const QHash<int, int> priority = {{4, 5}, {5, 4}, {0, 3}, {2, 2}, {3, 2}, {1, 1}};
    static const QHash<int, QString> names = {{0, QStringLiteral("active")},   {1, QStringLiteral("held")},
                                              {2, QStringLiteral("dialing")},  {3, QStringLiteral("alerting")},
                                              {4, QStringLiteral("incoming")}, {5, QStringLiteral("incoming")}};
    int best = -1, bestPrio = -1;
    QString number;
    for (const QStringList &c : std::as_const(m_clcc)) {
        if (c.size() < 3)
            continue;
        bool ok = false;
        const int stat = c[2].toInt(&ok);
        if (!ok)
            continue;
        if (priority.value(stat, 0) > bestPrio) {
            bestPrio = priority.value(stat, 0);
            best = stat;
            number = c.size() >= 6 ? c[5] : QString();
        }
    }
    if (best < 0) {
        setState(QStringLiteral("idle"), QString(), QString());
        return;
    }
    setState(names.value(best), number.isEmpty() ? m_number : number, m_clipName);
}

void CallManager::setState(const QString &state, const QString &number, const QString &clipName)
{
    const QString previous = m_state;
    if (state == QLatin1String("idle")) {
        const bool hadCall = previous != QLatin1String("idle") && !m_lastCallNumber.isEmpty();
        const QString finishedNumber = m_lastCallNumber;
        const QString finishedName = m_lastCallName;
        const QString finishedDir = (m_lastCallDirection == QLatin1String("incoming") && !m_lastCallWasActive)
                                        ? QStringLiteral("missed")
                                        : (m_lastCallDirection.isEmpty() ? QStringLiteral("outgoing") : m_lastCallDirection);
        m_lastCallNumber.clear();
        m_lastCallName.clear();
        m_lastCallDirection.clear();
        m_lastCallWasActive = false;

        m_number.clear();
        m_name.clear();
        m_clipName.clear();
        m_activeSince.invalidate();
        m_durationTimer.stop();
        m_pollTimer.stop();
        m_audioTimer.stop();

        if (hadCall) {
            recordLocalCall(finishedNumber, finishedName, finishedDir);
            const QString addr = m_address;
            if (!m_demo && !addr.isEmpty()) {
                QTimer::singleShot(2500, this, [this, addr] {
                    if (m_address == addr && m_state == QLatin1String("idle") && !m_contactsBusy)
                        fetchPhonebook(addr);
                });
            }
        }
    } else {
        m_number = number;
        const QString known = lookupName(number);
        m_name = !known.isEmpty() ? known : clipName;
        if (!m_number.isEmpty())
            m_lastCallNumber = m_number;
        if (!m_name.isEmpty())
            m_lastCallName = m_name;
        if (m_lastCallDirection.isEmpty()) {
            if (state == QLatin1String("incoming"))
                m_lastCallDirection = QStringLiteral("incoming");
            else if (state == QLatin1String("dialing") || state == QLatin1String("alerting"))
                m_lastCallDirection = QStringLiteral("outgoing");
        }
        if (state == QLatin1String("active")) {
            m_lastCallWasActive = true;
            if (!m_activeSince.isValid()) {
                m_activeSince.start();
                m_durationTimer.start();
            }
        }
        if (!m_demo)
            m_pollTimer.start();
        if (state != QLatin1String("incoming") && m_audioOnPhone) {
            m_audioTimer.start();
            if (previous == QLatin1String("idle") || previous == QLatin1String("incoming"))
                scheduleAudioEnforce();
        }
    }
    m_state = state;
    if (previous != state)
        qInfo("Telefon: %s -> %s", qPrintable(previous), qPrintable(state));
    emit changed();
    emit durationChanged();
}

// ---- Bedienung -----------------------------------------------------------------------
void CallManager::dial(const QString &number)
{
    const QString clean = sanitizeDialNumber(number);
    if (clean.isEmpty())
        return;
    if (m_demo) {
        m_lastCallDirection = QStringLiteral("outgoing");
        setState(QStringLiteral("dialing"), clean, QString());
        QTimer::singleShot(900, this, [this, clean] {
            if (m_state == QLatin1String("dialing") && m_number == clean)
                setState(QStringLiteral("alerting"), clean, QString());
        });
        return;
    }
    if (m_fd < 0)
        return;
    m_lastCallDirection = QStringLiteral("outgoing");
    m_lastCallNumber = clean;
    m_lastCallName = lookupName(clean);
    sendAt("ATD" + clean.toLatin1() + ";");
    if (m_audioOnPhone)
        scheduleAudioEnforce();
    QTimer::singleShot(400, this, &CallManager::requestCallList);
}

void CallManager::redial()
{
    if (m_demo) {
        if (!m_historyEntries.isEmpty())
            dial(m_historyEntries.first().number);
        return;
    }
    if (m_fd < 0)
        return;
    m_lastCallDirection = QStringLiteral("outgoing");
    sendAt("AT+BLDN");
    if (m_audioOnPhone)
        scheduleAudioEnforce();
    QTimer::singleShot(400, this, &CallManager::requestCallList);
}

void CallManager::answer()
{
    if (m_demo) {
        setState(QStringLiteral("active"), m_number, m_name);
        return;
    }
    sendAt("ATA");
    if (m_audioOnPhone)
        scheduleAudioEnforce();
    QTimer::singleShot(400, this, &CallManager::requestCallList);
}

void CallManager::hangup()
{
    if (m_demo) {
        setState(QStringLiteral("idle"), QString(), QString());
        return;
    }
    sendAt("AT+CHUP");
    QTimer::singleShot(400, this, &CallManager::requestCallList);
}

void CallManager::sendDigit(const QString &digit)
{
    static const QString allowed = QStringLiteral("0123456789*#");
    if (digit.size() == 1 && allowed.contains(digit))
        sendAt("AT+VTS=" + digit.toLatin1());
}

void CallManager::setAudioOnPhone(bool onPhone)
{
    if (m_audioOnPhone == onPhone)
        return;
    m_audioOnPhone = onPhone;
    if (m_settings->property("callAudioOnPhone").toBool() != onPhone)
        m_settings->setProperty("callAudioOnPhone", onPhone);
    if (onPhone) {
        if (m_state != QLatin1String("idle") && m_state != QLatin1String("incoming"))
            m_audioTimer.start();
        scheduleAudioEnforce();
    } else {
        m_audioTimer.stop();
        sendAt("AT+BCC");   // Handy soll die Sprachverbindung zum Auto aufbauen
    }
    emit changed();
}

void CallManager::scheduleAudioEnforce()
{
    enforceAudioRoute();
    QTimer::singleShot(250, this, &CallManager::enforceAudioRoute);
    QTimer::singleShot(700, this, &CallManager::enforceAudioRoute);
}

void CallManager::enforceAudioRoute()
{
#ifdef RHU_HAVE_BLUEZ
    if (!m_audioOnPhone || m_address.isEmpty())
        return;
    if (dropSco(m_address))
        qInfo("Telefon: Gesprächston aufs Handy gelegt");
#endif
}

// ---- Kontakte & Anrufliste (PBAP) --------------------------------------------------
QString CallManager::lookupName(const QString &number) const
{
    const QString key = numberKey(number);
    return key.size() >= 6 ? m_contacts.value(key) : QString();
}

QString CallManager::lookupContactName(const QString &number) const
{
    return lookupName(number);
}

QVariantList CallManager::searchContacts(const QString &query) const
{
    const QString q = query.trimmed().toLower();
    if (q.isEmpty())
        return m_contactsModel;
    const QString qDigits = digitsOnly(q);
    QVariantList out;
    out.reserve(qMin(100, m_contactEntries.size()));
    for (const ContactEntry &e : m_contactEntries) {
        const bool matchName = e.searchName.contains(q);
        const bool matchNum = !qDigits.isEmpty() && e.searchDigits.contains(qDigits);
        if (matchName || matchNum) {
            out.append(QVariantMap{
                {QStringLiteral("name"), e.name},
                {QStringLiteral("number"), e.number},
            });
            if (out.size() >= 100)
                break;
        }
    }
    return out;
}

void CallManager::refreshPhonebook()
{
    if (m_demo || m_address.isEmpty() || m_contactsBusy)
        return;
    fetchPhonebook(m_address);
}

void CallManager::loadPhonebookCache(const QString &address)
{
    if (m_contactsFor == address)
        return;
    m_contacts.clear();
    m_contactEntries.clear();
    m_contactsModel.clear();
    m_historyEntries.clear();
    m_historyModel.clear();
    m_contactsFor = address;

    const QString suffix = QString(address).remove(QLatin1Char(':')) + QStringLiteral(".vcf");
    QFile cf(AppSettings::dataDir() + QStringLiteral("/contacts-") + suffix);
    if (cf.open(QIODevice::ReadOnly))
        parseVcards(cf.read(kMaxVcardBytes));
    else
        emit contactsChanged();

    QFile hf(AppSettings::dataDir() + QStringLiteral("/history-") + suffix);
    if (hf.open(QIODevice::ReadOnly))
        parseHistoryVcards(hf.read(kMaxVcardBytes));
    else
        emit historyChanged();
}

void CallManager::finishPbap()
{
#ifdef RHU_HAVE_BLUEZ
    if (!m_pbapSession.isEmpty()) {
        QDBusMessage rm = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"),
                                                         QStringLiteral("org.bluez.obex.Client1"),
                                                         QStringLiteral("RemoveSession"));
        rm << QVariant::fromValue(QDBusObjectPath(m_pbapSession));
        obexBus().asyncCall(rm);
        m_pbapSession.clear();
    }
#endif
    if (!m_pbapTmpFile.isEmpty()) {
        QFile::remove(m_pbapTmpFile);
        m_pbapTmpFile.clear();
    }
    if (m_contactsBusy) {
        m_contactsBusy = false;
        emit syncChanged();
    }
}

void CallManager::fetchPhonebook(const QString &address)
{
#ifdef RHU_HAVE_BLUEZ
    QDBusConnection bus = obexBus();
    if (m_contactsBusy || !bus.isConnected())
        return;
    m_contactsBusy = true;
    emit syncChanged();
    QDBusMessage msg = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"),
                                                      QStringLiteral("org.bluez.obex.Client1"), QStringLiteral("CreateSession"));
    msg << address << QVariantMap{{QStringLiteral("Target"), QStringLiteral("pbap")}};
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, address] {
        watcher->deleteLater();
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (reply.isError()) {
            finishPbap();
            qWarning("Telefon: Kontakte nicht lesbar (am Handy freigeben?): %s", qPrintable(reply.error().message()));
            return;
        }
        const QString session = reply.value().path();
        m_pbapSession = session;
        pullPbapFolder(session, address, QStringLiteral("pb"), true);
    });
#else
    Q_UNUSED(address)
#endif
}

void CallManager::pullPbapFolder(const QString &session, const QString &address, const QString &folder, bool thenHistory)
{
#ifdef RHU_HAVE_BLUEZ
    const QString pbap = QStringLiteral("org.bluez.obex.PhonebookAccess1");
    const bool isHistory = (folder == QLatin1String("cch"));
    auto nextOrFinish = [this, session, address, thenHistory] {
        if (thenHistory && m_pbapSession == session && m_address == address)
            pullPbapFolder(session, address, QStringLiteral("cch"), false);
        else
            finishPbap();
    };

    QDBusMessage select = QDBusMessage::createMethodCall(kObex, session, pbap, QStringLiteral("Select"));
    select << QStringLiteral("int") << folder;
    auto *selWatcher = new QDBusPendingCallWatcher(obexBus().asyncCall(select, 10000), this);
    connect(selWatcher, &QDBusPendingCallWatcher::finished, this, [this, selWatcher, session, pbap, address, folder, isHistory, nextOrFinish] {
        selWatcher->deleteLater();
        QDBusPendingReply<void> selReply = *selWatcher;
        if (selReply.isError()) {
            qWarning("Telefon: PBAP-Ordner '%s' fehlgeschlagen: %s",
                     qPrintable(folder), qPrintable(selReply.error().message()));
            nextOrFinish();
            return;
        }
        const QString tmp = isHistory ? QStringLiteral("/run/ralliart/history.vcf")
                                      : QStringLiteral("/run/ralliart/contacts.vcf");
        QFile::remove(tmp);
        m_pbapTmpFile = tmp;

        QVariantMap filter{{QStringLiteral("Format"), QStringLiteral("vcard30")}};
        if (isHistory) {
            filter.insert(QStringLiteral("Fields"),
                          QStringList{QStringLiteral("FN"), QStringLiteral("N"), QStringLiteral("TEL"),
                                      QStringLiteral("X-IRMC-CALL-DATETIME")});
            filter.insert(QStringLiteral("MaxListCount"), QVariant::fromValue<quint16>(40));
        } else {
            filter.insert(QStringLiteral("Fields"),
                          QStringList{QStringLiteral("FN"), QStringLiteral("N"), QStringLiteral("TEL")});
        }
        QDBusMessage pull = QDBusMessage::createMethodCall(kObex, session, pbap, QStringLiteral("PullAll"));
        pull << tmp << filter;
        auto *pullWatcher = new QDBusPendingCallWatcher(obexBus().asyncCall(pull, 10000), this);
        connect(pullWatcher, &QDBusPendingCallWatcher::finished, this, [this, pullWatcher, tmp, address, isHistory, nextOrFinish] {
            pullWatcher->deleteLater();
            const QDBusMessage started = pullWatcher->reply();
            if (started.type() != QDBusMessage::ReplyMessage || started.arguments().isEmpty()) {
                qWarning("Telefon: PBAP PullAll fehlgeschlagen: %s", qPrintable(started.errorMessage()));
                nextOrFinish();
                return;
            }
            const QString transfer = started.arguments().constFirst().value<QDBusObjectPath>().path();
            auto tries = std::make_shared<int>(0);
            auto pollStep = std::make_shared<std::function<void()>>();
            std::weak_ptr<std::function<void()>> weakPoll = pollStep;
            *pollStep = [this, transfer, tmp, address, isHistory, tries, weakPoll, nextOrFinish] {
                auto keepAlive = weakPoll.lock();
                if (!keepAlive)
                    return;
                QDBusMessage get = QDBusMessage::createMethodCall(kObex, transfer, kPropsIf, QStringLiteral("Get"));
                get << QStringLiteral("org.bluez.obex.Transfer1") << QStringLiteral("Status");
                auto *tw = new QDBusPendingCallWatcher(obexBus().asyncCall(get, 2000), this);
                connect(tw, &QDBusPendingCallWatcher::finished, this, [this, tw, tmp, address, isHistory, tries, keepAlive, nextOrFinish] {
                    tw->deleteLater();
                    QDBusPendingReply<QDBusVariant> r = *tw;
                    bool done = false;
                    bool failed = false;
                    if (r.isError()) {
                        if (r.error().name() == QLatin1String("org.freedesktop.DBus.Error.UnknownObject")) {
                            QFile check(tmp);
                            if (check.open(QIODevice::ReadOnly)) {
                                const QByteArray preview = check.read(kMaxVcardBytes);
                                if (!preview.isEmpty() && preview.contains("BEGIN:VCARD") && preview.contains("END:VCARD"))
                                    done = true;
                            }
                        }
                        if (!done)
                            failed = true;
                    } else {
                        const QString status = r.value().variant().toString();
                        if (status == QLatin1String("complete"))
                            done = true;
                        else if (status == QLatin1String("error"))
                            failed = true;
                    }

                    if (!done && !failed && ++*tries < 150) {
                        QTimer::singleShot(400, this, [keepAlive] { (*keepAlive)(); });
                        return;
                    }

                    QByteArray data;
                    if (done) {
                        QFile f(tmp);
                        if (f.open(QIODevice::ReadOnly))
                            data = f.read(kMaxVcardBytes);
                    }
                    QFile::remove(tmp);

                    if (done && !data.isEmpty() && data.contains("BEGIN:VCARD") && data.contains("END:VCARD")) {
                        const QString prefix = isHistory ? QStringLiteral("/history-") : QStringLiteral("/contacts-");
                        const QString cache = AppSettings::dataDir() + prefix
                                              + QString(address).remove(QLatin1Char(':')) + QStringLiteral(".vcf");
                        QSaveFile out(cache);
                        if (out.open(QIODevice::WriteOnly)) {
                            if (out.write(data) == data.size())
                                out.commit();
                            else
                                out.cancelWriting();
                        }
                        if (m_contactsFor == address) {
                            if (isHistory) {
                                parseHistoryVcards(data);
                                qInfo("Telefon: %lld Einträge in der Anrufliste", qlonglong(m_historyEntries.size()));
                            } else {
                                parseVcards(data);
                                qInfo("Telefon: %lld Kontakte aus dem Adressbuch", qlonglong(m_contactEntries.size()));
                                if (!m_number.isEmpty() && m_name.isEmpty()) {
                                    m_name = lookupName(m_number);
                                    emit changed();
                                }
                            }
                        }
                    }
                    nextOrFinish();
                });
            };
            QTimer::singleShot(400, this, [pollStep] { (*pollStep)(); });
        });
    });
#else
    Q_UNUSED(session) Q_UNUSED(address) Q_UNUSED(folder) Q_UNUSED(thenHistory)
#endif
}

void CallManager::parseVcards(const QByteArray &data)
{
    m_contacts.clear();
    m_contactEntries.clear();

    // vCard 2.1/3.0: gefaltete Zeilen & Quoted-Printable-Weichumbrüche zusammenführen
    QString text = QString::fromUtf8(data);
    text.replace(QStringLiteral("=\r\n"), QString())
        .replace(QStringLiteral("=\n"), QString())
        .replace(QStringLiteral("\r\n "), QString())
        .replace(QStringLiteral("\n "), QString())
        .replace(QStringLiteral("\r\n\t"), QString())
        .replace(QStringLiteral("\n\t"), QString());

    QString name;
    QStringList numbers;
    QSet<QString> seen;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        const QString header = line.left(colon);
        const int semi = header.indexOf(QLatin1Char(';'));
        const QString field = (semi >= 0 ? header.left(semi) : header).trimmed().toUpper();
        const int dot = field.lastIndexOf(QLatin1Char('.'));
        const QString prop = dot >= 0 ? field.mid(dot + 1) : field;
        const QString value = line.mid(colon + 1);

        if (prop == QLatin1String("BEGIN") && value.trimmed().compare(QLatin1String("VCARD"), Qt::CaseInsensitive) == 0) {
            name.clear();
            numbers.clear();
        } else if (prop == QLatin1String("FN")) {
            name = decodeVcardValue(header, value);
        } else if (prop == QLatin1String("N") && name.isEmpty()) {
            const QStringList n = decodeVcardValue(header, value).split(QLatin1Char(';'));
            name = (n.value(1) + QLatin1Char(' ') + n.value(0)).trimmed();
        } else if (prop == QLatin1String("TEL")) {
            const QString num = value.trimmed();
            if (!num.isEmpty())
                numbers << num;
        } else if (prop == QLatin1String("END") && value.trimmed().compare(QLatin1String("VCARD"), Qt::CaseInsensitive) == 0) {
            if (!name.isEmpty()) {
                for (const QString &n : std::as_const(numbers)) {
                    const QString key = numberKey(n);
                    const QString clean = sanitizeDialNumber(n);
                    if (clean.isEmpty())
                        continue;
                    if (key.size() >= 6)
                        m_contacts.insert(key, name);
                    const QString dedup = name.toLower() + QLatin1Char('|') + (key.isEmpty() ? clean : key);
                    if (!seen.contains(dedup)) {
                        seen.insert(dedup);
                        m_contactEntries.append({name, n, key, name.toLower(), digitsOnly(n)});
                    }
                }
            }
        }
    }

    std::sort(m_contactEntries.begin(), m_contactEntries.end(), [](const ContactEntry &a, const ContactEntry &b) {
        const int cmp = QString::localeAwareCompare(a.name, b.name);
        return cmp != 0 ? cmp < 0 : a.number < b.number;
    });
    rebuildContactsModel();

    // Namen in bereits geladener Anrufliste ggf. nachschlagen
    bool historyUpdated = false;
    for (HistoryEntry &h : m_historyEntries) {
        if (h.name.isEmpty() && !h.number.isEmpty()) {
            const QString resolved = lookupName(h.number);
            if (!resolved.isEmpty()) {
                h.name = resolved;
                historyUpdated = true;
            }
        }
    }
    if (historyUpdated)
        rebuildHistoryModel();
}

void CallManager::parseHistoryVcards(const QByteArray &data)
{
    m_historyEntries.clear();

    QString text = QString::fromUtf8(data);
    text.replace(QStringLiteral("=\r\n"), QString())
        .replace(QStringLiteral("=\n"), QString())
        .replace(QStringLiteral("\r\n "), QString())
        .replace(QStringLiteral("\n "), QString())
        .replace(QStringLiteral("\r\n\t"), QString())
        .replace(QStringLiteral("\n\t"), QString());

    QString name, number, direction, timeText;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        const QString header = line.left(colon);
        const int semi = header.indexOf(QLatin1Char(';'));
        const QString field = (semi >= 0 ? header.left(semi) : header).trimmed().toUpper();
        const int dot = field.lastIndexOf(QLatin1Char('.'));
        const QString prop = dot >= 0 ? field.mid(dot + 1) : field;
        const QString value = line.mid(colon + 1);

        if (prop == QLatin1String("BEGIN") && value.trimmed().compare(QLatin1String("VCARD"), Qt::CaseInsensitive) == 0) {
            name.clear();
            number.clear();
            direction = QStringLiteral("incoming");
            timeText.clear();
        } else if (prop == QLatin1String("FN")) {
            name = decodeVcardValue(header, value);
        } else if (prop == QLatin1String("N") && name.isEmpty()) {
            const QStringList n = decodeVcardValue(header, value).split(QLatin1Char(';'));
            name = (n.value(1) + QLatin1Char(' ') + n.value(0)).trimmed();
        } else if (prop == QLatin1String("TEL") && number.isEmpty()) {
            number = value.trimmed();
        } else if (prop == QLatin1String("X-IRMC-CALL-DATETIME")) {
            const QString upperHdr = header.toUpper();
            if (upperHdr.contains(QLatin1String("MISSED")))
                direction = QStringLiteral("missed");
            else if (upperHdr.contains(QLatin1String("DIALED")))
                direction = QStringLiteral("outgoing");
            else if (upperHdr.contains(QLatin1String("RECEIVED")))
                direction = QStringLiteral("incoming");
            timeText = formatCallTime(value);
        } else if (prop == QLatin1String("END") && value.trimmed().compare(QLatin1String("VCARD"), Qt::CaseInsensitive) == 0) {
            if (number.isEmpty() && name.isEmpty())
                continue;
            if (name.isEmpty() && !number.isEmpty())
                name = lookupName(number);
            m_historyEntries.append({name, number, direction, timeText});
            if (m_historyEntries.size() >= 40)
                break;
        }
    }
    rebuildHistoryModel();
}

void CallManager::rebuildContactsModel()
{
    m_contactsModel.clear();
    m_contactsModel.reserve(m_contactEntries.size());
    for (const ContactEntry &e : std::as_const(m_contactEntries)) {
        m_contactsModel.append(QVariantMap{
            {QStringLiteral("name"), e.name},
            {QStringLiteral("number"), e.number},
        });
    }
    emit contactsChanged();
}

void CallManager::rebuildHistoryModel()
{
    m_historyModel.clear();
    m_historyModel.reserve(m_historyEntries.size());
    for (const HistoryEntry &h : std::as_const(m_historyEntries)) {
        m_historyModel.append(QVariantMap{
            {QStringLiteral("name"), h.name},
            {QStringLiteral("number"), h.number},
            {QStringLiteral("direction"), h.direction},
            {QStringLiteral("timeText"), h.timeText},
        });
    }
    emit historyChanged();
}

void CallManager::recordLocalCall(const QString &number, const QString &name, const QString &direction)
{
    const QString resolved = name.isEmpty() ? lookupName(number) : name;
    const QString timeStr = QStringLiteral("Heute, ") + QTime::currentTime().toString(QStringLiteral("HH:mm"));
    m_historyEntries.prepend({resolved, number, direction, timeStr});
    if (m_historyEntries.size() > 40)
        m_historyEntries.resize(40);
    rebuildHistoryModel();
}

// ---- Desktop-Demo ------------------------------------------------------------------------
void CallManager::startDemo()
{
    m_demo = true;
    m_phoneName = QStringLiteral("Pixel 8");
    const QList<QPair<QString, QString>> demoContacts = {
        {QStringLiteral("Anna Bauer"), QStringLiteral("+43 664 5512098")},
        {QStringLiteral("Lukas Berger"), QStringLiteral("+43 676 8120345")},
        {QStringLiteral("Patrik Gruber"), QStringLiteral("+43 660 1234567")},
        {QStringLiteral("Werkstatt Huber"), QStringLiteral("+43 732 601234")},
    };
    m_contacts.clear();
    m_contactEntries.clear();
    for (const auto &c : demoContacts) {
        const QString key = numberKey(c.second);
        m_contacts.insert(key, c.first);
        m_contactEntries.append({c.first, c.second, key, c.first.toLower(), digitsOnly(c.second)});
    }
    rebuildContactsModel();

    m_historyEntries = {
        {QStringLiteral("Patrik Gruber"), QStringLiteral("+43 660 1234567"), QStringLiteral("missed"), QStringLiteral("Heute, 18:42")},
        {QStringLiteral("Anna Bauer"), QStringLiteral("+43 664 5512098"), QStringLiteral("outgoing"), QStringLiteral("Heute, 14:15")},
        {QStringLiteral("Werkstatt Huber"), QStringLiteral("+43 732 601234"), QStringLiteral("incoming"), QStringLiteral("Gestern, 16:08")},
    };
    rebuildHistoryModel();
    emit changed();

    if (qEnvironmentVariableIntValue("RHU_CALL_DEMO_NO_RING") == 1)
        return;

    QTimer::singleShot(qEnvironmentVariableIsSet("RHU_CALL_DEMO_DELAY") ? qEnvironmentVariableIntValue("RHU_CALL_DEMO_DELAY") : 3000,
                       this, [this] {
        // RHU_CALL_DEMO_OUT=1: ausgehender Anruf (klingelt beim anderen)
        if (qEnvironmentVariableIntValue("RHU_CALL_DEMO_OUT") == 1) {
            setState(QStringLiteral("alerting"), QStringLiteral("+43 660 1234567"), QString());
            return;
        }
        setState(QStringLiteral("incoming"), QStringLiteral("+43 660 1234567"), QString());
        if (qEnvironmentVariableIntValue("RHU_CALL_DEMO_ACTIVE") == 1)
            answer();
    });
}
