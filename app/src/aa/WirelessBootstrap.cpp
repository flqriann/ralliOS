#include "aa/WirelessBootstrap.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QSocketNotifier>
#include <QtEndian>

#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <unistd.h>

#include <aap_protobuf/aaw/MessageId.pb.h>
#include <aap_protobuf/aaw/WifiInfoResponse.pb.h>
#include <aap_protobuf/aaw/WifiStartRequest.pb.h>

namespace aaw = aap_protobuf::aaw;
namespace wifi = aap_protobuf::service::wifiprojection::message;

namespace {
const QString kProfilePath = QStringLiteral("/ralliart/aawireless");
const QString kAaWirelessUuid = QStringLiteral("4de17a00-52cb-11e6-bdf4-0800200c9a66");
const QString kApEnv = QStringLiteral("/run/ralliart/wifi-ap.env");
constexpr int kMaxRxBuffer = 64 * 1024;

// Minimaler Protobuf-Decoder für Feld 1 (varint status) von WifiConnectionStatus.
// Vermeidet Abhängigkeit von einem optionalen/versionsspezifischen .pb.h-Header.
bool parseProtobufVarint(const uint8_t *data, size_t size, size_t &pos, uint64_t &out)
{
    out = 0;
    int shift = 0;
    while (pos < size && shift < 64) {
        const uint8_t b = data[pos++];
        out |= uint64_t(b & 0x7fu) << shift;
        if ((b & 0x80u) == 0)
            return true;
        shift += 7;
    }
    return false;
}

bool parseWifiConnectionStatus(const QByteArray &payload, int32_t &statusOut)
{
    const auto *data = reinterpret_cast<const uint8_t *>(payload.constData());
    const size_t size = size_t(payload.size());
    size_t pos = 0;
    while (pos < size) {
        uint64_t tag = 0;
        if (!parseProtobufVarint(data, size, pos, tag))
            return false;
        const uint64_t fieldNumber = tag >> 3;
        const uint64_t wireType = tag & 0x7u;
        if (fieldNumber == 1 && wireType == 0) {
            uint64_t val = 0;
            if (!parseProtobufVarint(data, size, pos, val))
                return false;
            statusOut = static_cast<int32_t>(val);
            return true;
        }
        switch (wireType) {
        case 0: {
            uint64_t skip = 0;
            if (!parseProtobufVarint(data, size, pos, skip))
                return false;
            break;
        }
        case 1:
            if (size - pos < 8)
                return false;
            pos += 8;
            break;
        case 2: {
            uint64_t len = 0;
            if (!parseProtobufVarint(data, size, pos, len) || len > size - pos)
                return false;
            pos += size_t(len);
            break;
        }
        case 5:
            if (size - pos < 4)
                return false;
            pos += 4;
            break;
        default:
            return false;
        }
    }
    return false;
}
} // namespace

void BluezProfileAdaptor::NewConnection(const QDBusObjectPath &device, const QDBusUnixFileDescriptor &fd,
                                        const QVariantMap &)
{
    // QDBusUnixFileDescriptor schliesst sein fd selbst -> mit CLOEXEC duplizieren
    const int dupFd = fd.isValid() ? ::fcntl(fd.fileDescriptor(), F_DUPFD_CLOEXEC, 0) : -1;
    m_bootstrap->newConnection(device.path(), dupFd);
}

WirelessBootstrap::WirelessBootstrap(quint16 tcpPort, QObject *parent)
    : QObject(parent)
    , m_port(tcpPort)
{
}

WirelessBootstrap::~WirelessBootstrap()
{
    disconnectDevice();
    if (m_objectRegistered) {
        QDBusConnection bus = QDBusConnection::systemBus();
        if (bus.isConnected()) {
            QDBusMessage unreg = QDBusMessage::createMethodCall(
                QStringLiteral("org.bluez"), QStringLiteral("/org/bluez"),
                QStringLiteral("org.bluez.ProfileManager1"), QStringLiteral("UnregisterProfile"));
            unreg << QVariant::fromValue(QDBusObjectPath(kProfilePath));
            bus.asyncCall(unreg);
            bus.unregisterObject(kProfilePath);
        }
        m_objectRegistered = false;
    }
}

bool WirelessBootstrap::start()
{
    m_started = true;
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return false;

    if (!m_bluezWatcher) {
        m_bluezWatcher = new QDBusServiceWatcher(QStringLiteral("org.bluez"), bus,
                                                 QDBusServiceWatcher::WatchForRegistration, this);
        connect(m_bluezWatcher, &QDBusServiceWatcher::serviceRegistered, this, [this] {
            if (m_started)
                start();
        });
    }

    if (!m_host) {
        m_host = new QObject(this);
        new BluezProfileAdaptor(m_host, this);
    }
    if (!m_objectRegistered) {
        if (!bus.registerObject(kProfilePath, m_host))
            return false;
        m_objectRegistered = true;
    }

    QVariantMap options;
    options.insert(QStringLiteral("Name"), QStringLiteral("Android Auto Wireless"));
    options.insert(QStringLiteral("Role"), QStringLiteral("server"));
    options.insert(QStringLiteral("Channel"), QVariant::fromValue<quint16>(8));
    options.insert(QStringLiteral("RequireAuthentication"), true);
    options.insert(QStringLiteral("RequireAuthorization"), false);

    QDBusInterface pm(QStringLiteral("org.bluez"), QStringLiteral("/org/bluez"),
                      QStringLiteral("org.bluez.ProfileManager1"), bus);
    QDBusReply<void> reply = pm.call(QStringLiteral("RegisterProfile"), QVariant::fromValue(QDBusObjectPath(kProfilePath)),
                                     kAaWirelessUuid, options);
    if (!reply.isValid()) {
        if (reply.error().name() == QLatin1String("org.bluez.Error.AlreadyExists"))
            return true;
        qWarning("Wireless AA: RegisterProfile fehlgeschlagen: %s", qPrintable(reply.error().message()));
        return false;
    }
    return true;
}

QVariantMap WirelessBootstrap::readApConfig() const
{
    QVariantMap cfg;
    QFile f(kApEnv);
    if (!f.open(QIODevice::ReadOnly))
        return cfg;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const int eq = line.indexOf('=');
        if (eq > 0)
            cfg.insert(QString::fromUtf8(line.left(eq)), QString::fromUtf8(line.mid(eq + 1)).trimmed());
    }
    return cfg;
}

void WirelessBootstrap::newConnection(const QString &device, int fd)
{
    disconnectDevice();
    if (fd < 0)
        return;
    if (m_filter && !m_filter(device)) {
        // In der Telefonliste ist Android Auto für dieses Handy abgewählt
        ::close(fd);
        return;
    }
    const QVariantMap ap = readApConfig();
    if (ap.isEmpty()) {
        ::close(fd);
        emit statusChanged(tr("WLAN-Access-Point läuft nicht"));
        return;
    }
    m_fd = fd;
    m_notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &WirelessBootstrap::onReadable);

    m_lastDevice = device;
    emit deviceStarted(device);
    emit statusChanged(tr("Wireless: Handy %1 verbunden").arg(device.section(QLatin1Char('/'), -1)));

    // Handy soll sich mit unserem AP verbinden und dann per TCP melden
    aaw::WifiStartRequest request;
    request.set_ip_address(ap.value(QStringLiteral("IP")).toString().toStdString());
    request.set_port(m_port);
    send(aaw::WIFI_START_REQUEST, request.SerializeAsString());
}

void WirelessBootstrap::disconnectDevice()
{
    if (m_notifier) {
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
    m_rx.clear();
    m_lastDevice.clear();
}

void WirelessBootstrap::onReadable()
{
    if (m_fd < 0)
        return;
    char buf[512];
    const ssize_t n = ::read(m_fd, buf, sizeof(buf));
    if (n < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
            return;
        disconnectDevice();
        return;
    }
    if (n == 0) {
        disconnectDevice();
        return;
    }
    if (m_rx.size() + int(n) > kMaxRxBuffer) {
        qWarning("Wireless AA: Empfangspuffer überlaufen, trenne Verbindung");
        disconnectDevice();
        return;
    }
    m_rx.append(buf, int(n));

    // Rahmen: [Laenge u16 BE][Nachrichten-ID u16 BE][Protobuf-Nutzdaten]
    while (m_fd >= 0 && m_rx.size() >= 4) {
        const quint16 length = qFromBigEndian<quint16>(m_rx.constData());
        const quint16 id = qFromBigEndian<quint16>(m_rx.constData() + 2);
        if (m_rx.size() < 4 + int(length))
            break;
        const QByteArray payload = m_rx.mid(4, int(length));
        m_rx.remove(0, 4 + int(length));
        handleMessage(id, payload);
    }
}

void WirelessBootstrap::handleMessage(quint16 id, const QByteArray &payload)
{
    switch (id) {
    case aaw::WIFI_INFO_REQUEST: {
        const QVariantMap ap = readApConfig();
        if (ap.isEmpty()) {
            emit statusChanged(tr("WLAN-Access-Point läuft nicht"));
            disconnectDevice();
            return;
        }
        aaw::WifiInfoResponse response;
        response.set_ssid(ap.value(QStringLiteral("SSID")).toString().toStdString());
        response.set_password(ap.value(QStringLiteral("PASSPHRASE")).toString().toStdString());
        response.set_bssid(ap.value(QStringLiteral("BSSID")).toString().toStdString());
        response.set_security_mode(wifi::WPA2_PERSONAL);
        response.set_access_point_type(wifi::DYNAMIC);
        send(aaw::WIFI_INFO_RESPONSE, response.SerializeAsString());
        emit statusChanged(tr("Wireless: WLAN-Daten gesendet"));
        break;
    }
    case aaw::WIFI_START_RESPONSE:
        emit statusChanged(tr("Wireless: Handy verbindet sich mit dem WLAN"));
        break;
    case aaw::WIFI_CONNECTION_STATUS: {
        int32_t status = 0;
        if (!payload.isEmpty() && parseWifiConnectionStatus(payload, status) && status != 0) {
            qWarning("Wireless AA: Handy meldet WLAN-Fehler (Status %d)", int(status));
            emit statusChanged(tr("Wireless: WLAN-Verbindung fehlgeschlagen (%1)").arg(status));
        } else {
            emit statusChanged(tr("Wireless: WLAN verbunden"));
        }
        break;
    }
    default:
        break;
    }
}

void WirelessBootstrap::send(quint16 id, const std::string &payload)
{
    if (m_fd < 0 || payload.size() > 0xffff)
        return;
    QByteArray frame(4, Qt::Uninitialized);
    qToBigEndian<quint16>(quint16(payload.size()), frame.data());
    qToBigEndian<quint16>(id, frame.data() + 2);
    frame.append(payload.data(), int(payload.size()));
    const char *ptr = frame.constData();
    size_t remaining = size_t(frame.size());
    while (remaining > 0) {
        const ssize_t written = ::write(m_fd, ptr, remaining);
        if (written < 0) {
            if (errno == EINTR)
                continue;
            disconnectDevice();
            return;
        }
        if (written == 0) {
            disconnectDevice();
            return;
        }
        ptr += written;
        remaining -= size_t(written);
    }
}
