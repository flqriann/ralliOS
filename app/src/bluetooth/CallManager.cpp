#include "bluetooth/CallManager.h"

#include "core/AppSettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QSaveFile>
#include <QSocketNotifier>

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
        loadContacts(address);
        QTimer::singleShot(4000, this, [this, address] {
            if (m_address == address)
                fetchContacts(address);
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
        m_number.clear();
        m_name.clear();
        m_clipName.clear();
        m_activeSince.invalidate();
        m_durationTimer.stop();
        m_pollTimer.stop();
        m_audioTimer.stop();
    } else {
        m_number = number;
        const QString known = lookupName(number);
        m_name = !known.isEmpty() ? known : clipName;
        if (state == QLatin1String("active") && !m_activeSince.isValid()) {
            m_activeSince.start();
            m_durationTimer.start();
        }
        if (!m_demo)
            m_pollTimer.start();
        if (state != QLatin1String("incoming") && m_audioOnPhone)
            m_audioTimer.start();
    }
    m_state = state;
    if (previous != state)
        qInfo("Telefon: %s -> %s", qPrintable(previous), qPrintable(state));
    emit changed();
    emit durationChanged();
}

// ---- Bedienung -----------------------------------------------------------------------
void CallManager::answer()
{
    if (m_demo) {
        setState(QStringLiteral("active"), m_number, m_name);
        return;
    }
    sendAt("ATA");
    QTimer::singleShot(400, this, &CallManager::requestCallList);
}

void CallManager::hangup()
{
    if (m_demo) {
        setState(QStringLiteral("idle"), QString(), QString());
        QTimer::singleShot(8000, this, &CallManager::startDemo);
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
    m_settings->setProperty("callAudioOnPhone", onPhone);
    if (onPhone) {
        if (m_state != QLatin1String("idle") && m_state != QLatin1String("incoming"))
            m_audioTimer.start();
        enforceAudioRoute();
    } else {
        m_audioTimer.stop();
        sendAt("AT+BCC");   // Handy soll die Sprachverbindung zum Auto aufbauen
    }
    emit changed();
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

// ---- Kontakte (PBAP) ---------------------------------------------------------------
QString CallManager::lookupName(const QString &number) const
{
    const QString key = numberKey(number);
    return key.size() >= 6 ? m_contacts.value(key) : QString();
}

void CallManager::loadContacts(const QString &address)
{
    if (m_contactsFor == address)
        return;
    m_contacts.clear();
    m_contactsFor = address;
    QFile f(AppSettings::dataDir() + QStringLiteral("/contacts-") + QString(address).remove(QLatin1Char(':')) + QStringLiteral(".vcf"));
    if (f.open(QIODevice::ReadOnly))
        parseVcards(f.read(kMaxVcardBytes));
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
    m_contactsBusy = false;
}

void CallManager::fetchContacts(const QString &address)
{
#ifdef RHU_HAVE_BLUEZ
    QDBusConnection bus = obexBus();
    if (m_contactsBusy || !bus.isConnected())
        return;
    m_contactsBusy = true;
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
        const QString pbap = QStringLiteral("org.bluez.obex.PhonebookAccess1");

        QDBusMessage select = QDBusMessage::createMethodCall(kObex, session, pbap, QStringLiteral("Select"));
        select << QStringLiteral("int") << QStringLiteral("pb");
        auto *selWatcher = new QDBusPendingCallWatcher(obexBus().asyncCall(select, 10000), this);
        connect(selWatcher, &QDBusPendingCallWatcher::finished, this, [this, selWatcher, session, pbap, address] {
            selWatcher->deleteLater();
            QDBusPendingReply<void> selReply = *selWatcher;
            if (selReply.isError()) {
                qWarning("Telefon: Adressbuch-Auswahl fehlgeschlagen: %s", qPrintable(selReply.error().message()));
                finishPbap();
                return;
            }
            const QString tmp = QStringLiteral("/run/ralliart/contacts.vcf");
            QFile::remove(tmp);
            m_pbapTmpFile = tmp;
            QDBusMessage pull = QDBusMessage::createMethodCall(kObex, session, pbap, QStringLiteral("PullAll"));
            pull << tmp << QVariantMap{{QStringLiteral("Format"), QStringLiteral("vcard30")},
                                       {QStringLiteral("Fields"), QStringList{QStringLiteral("FN"), QStringLiteral("N"), QStringLiteral("TEL")}}};
            auto *pullWatcher = new QDBusPendingCallWatcher(obexBus().asyncCall(pull, 10000), this);
            connect(pullWatcher, &QDBusPendingCallWatcher::finished, this, [this, pullWatcher, tmp, address] {
                pullWatcher->deleteLater();
                const QDBusMessage started = pullWatcher->reply();
                if (started.type() != QDBusMessage::ReplyMessage || started.arguments().isEmpty()) {
                    qWarning("Telefon: Kontakte laden fehlgeschlagen: %s", qPrintable(started.errorMessage()));
                    finishPbap();
                    return;
                }
                const QString transfer = started.arguments().constFirst().value<QDBusObjectPath>().path();
                auto tries = std::make_shared<int>(0);
                auto pollStep = std::make_shared<std::function<void()>>();
                std::weak_ptr<std::function<void()>> weakPoll = pollStep;
                *pollStep = [this, transfer, tmp, address, tries, weakPoll] {
                    auto keepAlive = weakPoll.lock();
                    if (!keepAlive)
                        return;
                    QDBusMessage get = QDBusMessage::createMethodCall(kObex, transfer, kPropsIf, QStringLiteral("Get"));
                    get << QStringLiteral("org.bluez.obex.Transfer1") << QStringLiteral("Status");
                    auto *tw = new QDBusPendingCallWatcher(obexBus().asyncCall(get, 2000), this);
                    connect(tw, &QDBusPendingCallWatcher::finished, this, [this, tw, tmp, address, tries, keepAlive] {
                        tw->deleteLater();
                        QDBusPendingReply<QDBusVariant> r = *tw;
                        bool done = false;
                        bool failed = false;
                        if (r.isError()) {
                            // Transfer-Objekt verschwindet nach Abschluss -> nur bei UnknownObject + vollständiger vCard akzeptieren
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
                        finishPbap();

                        // Cache niemals mit leerer oder abgebrochener Datei überschreiben
                        if (!done || data.isEmpty() || !data.contains("BEGIN:VCARD") || !data.contains("END:VCARD"))
                            return;

                        if (m_contactsFor == address) {
                            m_contacts.clear();
                            parseVcards(data);
                            qInfo("Telefon: %lld Nummern aus dem Adressbuch", qlonglong(m_contacts.size()));
                            if (!m_number.isEmpty() && m_name.isEmpty()) {
                                m_name = lookupName(m_number);
                                emit changed();
                            }
                        }
                        const QString cache = AppSettings::dataDir() + QStringLiteral("/contacts-")
                                              + QString(address).remove(QLatin1Char(':')) + QStringLiteral(".vcf");
                        QSaveFile out(cache);
                        if (out.open(QIODevice::WriteOnly)) {
                            if (out.write(data) == data.size())
                                out.commit();
                            else
                                out.cancelWriting();
                        }
                    });
                };
                QTimer::singleShot(400, this, [pollStep] { (*pollStep)(); });
            });
        });
    });
#else
    Q_UNUSED(address)
#endif
}

void CallManager::parseVcards(const QByteArray &data)
{
    // vCard 3.0, gefaltete Zeilen (Fortsetzung beginnt mit Leerzeichen oder Tab) zusammenführen
    QString text = QString::fromUtf8(data);
    text.replace(QStringLiteral("\r\n "), QString())
        .replace(QStringLiteral("\n "), QString())
        .replace(QStringLiteral("\r\n\t"), QString())
        .replace(QStringLiteral("\n\t"), QString());
    QString name;
    QStringList numbers;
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
            name = value.trimmed();
        } else if (prop == QLatin1String("N") && name.isEmpty()) {
            // N:Nachname;Vorname;...
            const QStringList n = value.split(QLatin1Char(';'));
            name = (n.value(1) + QLatin1Char(' ') + n.value(0)).trimmed();
        } else if (prop == QLatin1String("TEL")) {
            numbers << value;
        } else if (prop == QLatin1String("END") && value.trimmed().compare(QLatin1String("VCARD"), Qt::CaseInsensitive) == 0) {
            if (!name.isEmpty()) {
                for (const QString &n : std::as_const(numbers)) {
                    const QString key = numberKey(n);
                    if (key.size() >= 6)
                        m_contacts.insert(key, name);
                }
            }
        }
    }
}

// ---- Desktop-Demo ------------------------------------------------------------------------
void CallManager::startDemo()
{
    m_demo = true;
    m_phoneName = QStringLiteral("Pixel 8");
    emit changed();
    QTimer::singleShot(qEnvironmentVariableIsSet("RHU_CALL_DEMO_DELAY") ? qEnvironmentVariableIntValue("RHU_CALL_DEMO_DELAY") : 3000,
                       this, [this] {
        m_contacts.insert(numberKey(QStringLiteral("+43 660 1234567")), QStringLiteral("Patrik Gruber"));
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
