#include "bluetooth/BluetoothManager.h"

#include "bluetooth/BluezAgent.h"
#include "core/AppSettings.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <memory>

using InterfaceMap = QMap<QString, QVariantMap>;
using ManagedObjects = QMap<QDBusObjectPath, InterfaceMap>;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ManagedObjects)

namespace {
const QString kBluez = QStringLiteral("org.bluez");
const QString kAdapterIf = QStringLiteral("org.bluez.Adapter1");
const QString kDeviceIf = QStringLiteral("org.bluez.Device1");
const QString kPlayerIf = QStringLiteral("org.bluez.MediaPlayer1");
const QString kTransportIf = QStringLiteral("org.bluez.MediaTransport1");
const QString kPropsIf = QStringLiteral("org.freedesktop.DBus.Properties");

// Dienste auf der Handy-Seite (Bluetooth-UUIDs)
const QString kHfpAg = QStringLiteral("0000111f-0000-1000-8000-00805f9b34fb");    // Freisprechen
const QString kHspAg = QStringLiteral("00001112-0000-1000-8000-00805f9b34fb");    // Headset
const QString kA2dpSrc = QStringLiteral("0000110a-0000-1000-8000-00805f9b34fb");  // Musik
const QString kAvrcpTg = QStringLiteral("0000110c-0000-1000-8000-00805f9b34fb");  // Fernbedienung
const QString kAaWireless = QStringLiteral("4de17a00-52cb-11e6-bdf4-0800200c9a66");

constexpr int kReconnectAttemptMs = 12000; // Zeit je Handy
constexpr int kReconnectRounds = 6;        // ca. 2-3 Minuten nach dem Start

QDBusConnection bus() { return QDBusConnection::systemBus(); }

// Verschachtelte a{sv} kommen je nach Weg als QDBusArgument, QDBusVariant
// oder schon als QVariantMap an
QVariantMap toMap(const QVariant &v)
{
    if (v.metaType() == QMetaType::fromType<QDBusVariant>())
        return toMap(v.value<QDBusVariant>().variant());
    if (v.metaType() == QMetaType::fromType<QDBusArgument>()) {
        QVariantMap map;
        const QDBusArgument arg = v.value<QDBusArgument>();
        arg >> map;
        return map;
    }
    return v.toMap();
}

void asyncCall(const QString &path, const QString &iface, const QString &method, const QVariantList &args = {})
{
    QDBusMessage msg = QDBusMessage::createMethodCall(kBluez, path, iface, method);
    msg.setArguments(args);
    bus().asyncCall(msg, 30000);
}

// obexd (Albumbilder) läuft auf einem eigenen Session-Bus, siehe /etc/init.d/S43obex
const QString kObexBusAddress = QStringLiteral("unix:path=/run/ralliart/dbus-session");
const QString kObexBusName = QStringLiteral("ralliart-obex");
const QString kObex = QStringLiteral("org.bluez.obex");

QDBusConnection obexBus()
{
    QDBusConnection c(kObexBusName);
    if (!c.isConnected()) {
        QDBusConnection::disconnectFromBus(kObexBusName);
        c = QDBusConnection::connectToBus(kObexBusAddress, kObexBusName);
    }
    return c;
}

QString storeKey(const QString &address, const QString &profile)
{
    return QStringLiteral("phones/%1/%2").arg(QString(address).remove(QLatin1Char(':')), profile);
}
} // namespace

BluetoothManager::BluetoothManager(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_store(AppSettings::dataDir() + QStringLiteral("/bluetooth.conf"), QSettings::IniFormat)
{
    qDBusRegisterMetaType<InterfaceMap>();
    qDBusRegisterMetaType<ManagedObjects>();

    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(250);
    connect(&m_refreshTimer, &QTimer::timeout, this, &BluetoothManager::refresh);

    m_pairingTimer.setSingleShot(true);
    m_pairingTimer.setInterval(180 * 1000);
    connect(&m_pairingTimer, &QTimer::timeout, this, [this] { setPairingMode(false); });

    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &BluetoothManager::reconnectStep);

    // Wiedergabeposition zwischen den AVRCP-Meldungen hochzählen
    m_positionTimer.setInterval(1000);
    connect(&m_positionTimer, &QTimer::timeout, this, &BluetoothManager::positionChanged);

    if (!bus().isConnected()) {
        qWarning("Bluetooth: kein D-Bus-Systembus");
        return;
    }

    // bluetoothd startet nach der UI -> auf den Dienst warten
    auto *watcher = new QDBusServiceWatcher(kBluez, bus(), QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &BluetoothManager::init);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        m_available = false;
        m_powered = false;
        m_pairingMode = false;
        m_pairingTimer.stop();
        m_adapterPath.clear();
        m_adapterName.clear();
        m_pairedPaths.clear();
        m_connectedPaths.clear();
        m_enforced.clear();
        m_connecting.clear();
        m_disconnecting.clear();
        m_devices.clear();
        m_connectedName.clear();
        m_reconnectName.clear();
        m_reconnectQueue.clear();
        m_reconnectTimer.stop();
        m_reconnectStarted = false;
        m_playerPath.clear();
        m_playerPlaying = false;
        m_title.clear();
        m_artist.clear();
        m_album.clear();
        m_duration = 0;
        m_position = 0;
        m_positionClock.invalidate();
        m_positionTimer.stop();
        m_obexPorts.clear();
        m_obexPortPending.clear();
        closeCoverSession();
        setCover({});
        clearPairingRequest();
        if (!m_streamingAddress.isEmpty()) {
            const QString prev = m_streamingAddress;
            m_streamingAddress.clear();
            emit musicStreamChanged(prev, false);
        }
        emit stateChanged();
        emit devicesChanged();
        emit playerChanged();
        emit positionChanged();
    });

    bus().connect(kBluez, QString(), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                  QStringLiteral("InterfacesAdded"), this, SLOT(onBluezSignal()));
    bus().connect(kBluez, QString(), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                  QStringLiteral("InterfacesRemoved"), this, SLOT(onBluezSignal()));
    bus().connect(kBluez, QString(), kPropsIf, QStringLiteral("PropertiesChanged"), this, SLOT(onBluezSignal()));
    bus().connect(kBluez, QString(), kPropsIf, QStringLiteral("PropertiesChanged"), this,
                  SLOT(onPropertiesChanged(QString,QVariantMap,QStringList)));

    auto *host = new QObject(this);
    m_agent = new BluezAgent(
        host, this,
        [this] { return m_pairingMode; },
        [this](const QString &devicePath) { return m_pairedPaths.contains(devicePath); });
    bus().registerObject(QString::fromLatin1(BluezAgent::kPath), host);

    if (bus().interface()->isServiceRegistered(kBluez))
        init();
}

BluetoothManager::~BluetoothManager()
{
    closeCoverSession();
    if (m_coverUrl.isLocalFile())
        QFile::remove(m_coverUrl.toLocalFile());
    for (const QString &f : std::as_const(m_inflightCoverFiles))
        QFile::remove(f);
    m_inflightCoverFiles.clear();
}

void BluetoothManager::init()
{
    // Beim letzten Mal per "Trennen" gesperrte Handys wieder zulassen: bei der
    // nächsten Fahrt sollen sie sich wie gewohnt automatisch verbinden.
    const QStringList blocked = m_store.value(QStringLiteral("blocked")).toStringList();
    for (const QString &path : blocked)
        asyncCall(path, kPropsIf, QStringLiteral("Set"),
                  {kDeviceIf, QStringLiteral("Blocked"), QVariant::fromValue(QDBusVariant(false))});
    m_store.remove(QStringLiteral("blocked"));
    m_store.sync();

    const QDBusObjectPath agentPath(QString::fromLatin1(BluezAgent::kPath));
    QDBusMessage reg = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/org/bluez"),
                                                      QStringLiteral("org.bluez.AgentManager1"),
                                                      QStringLiteral("RegisterAgent"));
    reg << QVariant::fromValue(agentPath) << QStringLiteral("DisplayYesNo");
    auto *watcher = new QDBusPendingCallWatcher(bus().asyncCall(reg, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, agentPath] {
        watcher->deleteLater();
        QDBusPendingReply<void> reply = *watcher;
        if (reply.isError() && reply.error().name() != QLatin1String("org.bluez.Error.AlreadyExists"))
            qWarning("Bluetooth: RegisterAgent fehlgeschlagen: %s", qPrintable(reply.error().message()));
        asyncCall(QStringLiteral("/org/bluez"), QStringLiteral("org.bluez.AgentManager1"),
                  QStringLiteral("RequestDefaultAgent"), {QVariant::fromValue(agentPath)});
    });
    refresh();
}

bool BluetoothManager::profileEnabled(const QString &address, const QString &profile) const
{
    return m_store.value(storeKey(address, profile), true).toBool();
}

bool BluetoothManager::musicAllowed(const QString &address) const
{
    return profileEnabled(address, QStringLiteral("music"));
}

bool BluetoothManager::androidAutoAllowed(const QString &devicePath) const
{
    if (!m_pairedPaths.contains(devicePath))
        return false;
    for (const QVariant &v : m_devices) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == devicePath)
            return d.value(QStringLiteral("useAndroidAuto")).toBool();
    }
    return false;
}

void BluetoothManager::setProfileEnabled(const QString &path, const QString &profile, bool enabled)
{
    QString address;
    bool connected = false;
    for (const QVariant &v : std::as_const(m_devices)) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == path) {
            address = d.value(QStringLiteral("address")).toString();
            connected = d.value(QStringLiteral("connected")).toBool();
        }
    }
    if (address.isEmpty())
        return;
    m_store.setValue(storeKey(address, profile), enabled);
    m_store.sync();

    // Bei bestehender Verbindung sofort umsetzen
    if (connected) {
        QStringList uuids;
        if (profile == QLatin1String("phone"))
            uuids = {kHfpAg, kHspAg};
        else if (profile == QLatin1String("music"))
            uuids = {kA2dpSrc, kAvrcpTg};
        for (const QString &uuid : std::as_const(uuids))
            asyncCall(path, kDeviceIf, enabled ? QStringLiteral("ConnectProfile") : QStringLiteral("DisconnectProfile"), {uuid});
    }
    refresh();
}

void BluetoothManager::enforceProfiles(const QString &path, const QString &address)
{
    // Handys verbinden sich gern mit allem, was sie können -> abgewählte Dienste trennen
    if (!profileEnabled(address, QStringLiteral("phone"))) {
        asyncCall(path, kDeviceIf, QStringLiteral("DisconnectProfile"), {kHfpAg});
        asyncCall(path, kDeviceIf, QStringLiteral("DisconnectProfile"), {kHspAg});
    }
    if (!profileEnabled(address, QStringLiteral("music"))) {
        asyncCall(path, kDeviceIf, QStringLiteral("DisconnectProfile"), {kA2dpSrc});
        asyncCall(path, kDeviceIf, QStringLiteral("DisconnectProfile"), {kAvrcpTg});
    }
}

void BluetoothManager::rememberRecent(const QString &path)
{
    QStringList recent = m_store.value(QStringLiteral("recent")).toStringList();
    if (!recent.isEmpty() && recent.first() == path)
        return;
    recent.removeAll(path);
    recent.prepend(path);
    while (recent.size() > 8)
        recent.removeLast();
    m_store.setValue(QStringLiteral("recent"), recent);
    m_store.sync();
}

void BluetoothManager::refresh()
{
    if (m_refreshPending) {
        m_refreshQueued = true;
        return;
    }
    m_refreshPending = true;
    m_refreshQueued = false;

    QDBusMessage call = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/"),
                                                       QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                       QStringLiteral("GetManagedObjects"));
    auto *watcher = new QDBusPendingCallWatcher(bus().asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_refreshPending = false;
        QDBusPendingReply<ManagedObjects> reply = *watcher;
        if (reply.isError()) {
            if (m_available) {
                m_available = false;
                emit stateChanged();
            }
            if (m_refreshQueued) {
                m_refreshQueued = false;
                m_refreshTimer.start();
            }
            return;
        }
        const ManagedObjects objects = reply.value();

        // ---- Adapter ---------------------------------------------------------------
        const bool prevAvailable = m_available;
        const QString prevAdapterName = m_adapterName;
        m_adapterPath.clear();
        m_adapterName.clear();
        m_powered = false;
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (!it->contains(kAdapterIf))
                continue;
            const QVariantMap a = it->value(kAdapterIf);
            m_adapterPath = it.key().path();
            m_adapterName = a.value(QStringLiteral("Alias")).toString();
            m_powered = a.value(QStringLiteral("Powered")).toBool();
            break;
        }
        m_available = !m_adapterPath.isEmpty();
        if (m_available && !m_powered)
            setAdapterProperty(QStringLiteral("Powered"), true);
        if (m_available != prevAvailable || m_adapterName != prevAdapterName)
            emit stateChanged();

        // ---- Telefonliste ----------------------------------------------------------
        const QStringList recent = m_store.value(QStringLiteral("recent")).toStringList();
        QVariantList devices;
        QSet<QString> pairedNow;
        QSet<QString> connectedNow;
        QString connectedName;
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (!it->contains(kDeviceIf))
                continue;
            const QVariantMap d = it->value(kDeviceIf);
            const bool paired = d.value(QStringLiteral("Paired")).toBool();
            const bool connected = d.value(QStringLiteral("Connected")).toBool();
            if (!paired && !connected)
                continue;
            const QString path = it.key().path();
            if (paired)
                pairedNow.insert(path);
            const QString name = d.value(QStringLiteral("Alias")).toString();
            const QString address = d.value(QStringLiteral("Address")).toString();
            const QStringList uuids = d.value(QStringLiteral("UUIDs")).toStringList();
            // Apple-Geräte: Hersteller-ID 0x004C in der Modalias
            const bool apple = d.value(QStringLiteral("Modalias")).toString().contains(QLatin1String("v004C"), Qt::CaseInsensitive);

            const bool hasPhone = uuids.contains(kHfpAg) || uuids.contains(kHspAg);
            const bool hasMusic = uuids.contains(kA2dpSrc);
            // Android Auto kabellos: Handy meldet den AA-Dienst oder ist ein Android-Telefon
            const bool hasAndroidAuto = uuids.contains(kAaWireless) || (!apple && hasPhone);
            const bool hasCarPlay = apple && hasPhone;

            if (paired && !d.value(QStringLiteral("Trusted")).toBool()) {
                asyncCall(path, kPropsIf, QStringLiteral("Set"),
                          {kDeviceIf, QStringLiteral("Trusted"), QVariant::fromValue(QDBusVariant(true))});
            }
            if (connected) {
                connectedNow.insert(path);
                if (connectedName.isEmpty())
                    connectedName = name;
                rememberRecent(path);
                if (!m_enforced.contains(path)) {
                    m_enforced.insert(path);
                    enforceProfiles(path, address);
                }
            }

            devices.append(QVariantMap{
                {QStringLiteral("path"), path},
                {QStringLiteral("name"), name},
                {QStringLiteral("address"), address},
                {QStringLiteral("connected"), connected},
                {QStringLiteral("disconnecting"), connected && m_disconnecting.contains(path)},
                {QStringLiteral("connecting"), !connected && m_connecting.contains(path)},
                {QStringLiteral("recentIndex"), recent.indexOf(path)},
                {QStringLiteral("hasPhone"), hasPhone},
                {QStringLiteral("hasMusic"), hasMusic},
                {QStringLiteral("hasAndroidAuto"), hasAndroidAuto},
                {QStringLiteral("hasCarPlay"), hasCarPlay},
                {QStringLiteral("usePhone"), profileEnabled(address, QStringLiteral("phone"))},
                {QStringLiteral("useMusic"), profileEnabled(address, QStringLiteral("music"))},
                {QStringLiteral("useAndroidAuto"), profileEnabled(address, QStringLiteral("androidauto"))},
            });
        }
        m_pairedPaths = pairedNow;
        // getrennte Handys dürfen beim nächsten Verbinden wieder geprüft werden
        m_enforced.intersect(connectedNow);
        // Übergänge abgeschlossen
        m_disconnecting.intersect(connectedNow);
        m_connecting.subtract(connectedNow);
        // Benachrichtigung bei neuen/getrennten Verbindungen
        for (const QVariant &v : std::as_const(devices)) {
            const QVariantMap d = v.toMap();
            const QString p = d.value(QStringLiteral("path")).toString();
            const QString n = d.value(QStringLiteral("name")).toString();
            if (connectedNow.contains(p) && !m_connectedPaths.contains(p))
                emit phoneConnected(n);
            else if (!connectedNow.contains(p) && m_connectedPaths.contains(p))
                emit phoneDisconnected(n);
        }
        m_connectedPaths = connectedNow;

        // zuletzt verbundene zuerst
        std::sort(devices.begin(), devices.end(), [](const QVariant &a, const QVariant &b) {
            const int ia = a.toMap().value(QStringLiteral("recentIndex")).toInt();
            const int ib = b.toMap().value(QStringLiteral("recentIndex")).toInt();
            return (ia < 0 ? 999 : ia) < (ib < 0 ? 999 : ib);
        });
        const QString prevReconnectName = m_reconnectName;
        if (!connectedName.isEmpty() && m_reconnectTimer.isActive()) {
            m_reconnectTimer.stop();
            m_reconnectName.clear();
        }
        const bool devicesDiff = (devices != m_devices) || (connectedName != m_connectedName)
                                 || (m_reconnectName != prevReconnectName);
        m_devices = devices;
        m_connectedName = connectedName;
        if (devicesDiff)
            emit devicesChanged();

        // ---- AVRCP-Player ----------------------------------------------------------
        // Handys melden teils mehrere Player (pro App); bevorzugt wird der, der
        // gerade spielt, dann einer mit Titel.
        QString playerPath;
        QVariantMap player;
        QVariantMap track;
        int bestScore = -1;
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (!it->contains(kPlayerIf))
                continue;
            const QVariantMap p = it->value(kPlayerIf);
            const QVariantMap t = toMap(p.value(QStringLiteral("Track")));
            const int score = (p.value(QStringLiteral("Status")).toString() == QLatin1String("playing") ? 2 : 0)
                              + (t.value(QStringLiteral("Title")).toString().isEmpty() ? 0 : 1);
            if (score > bestScore) {
                bestScore = score;
                playerPath = it.key().path();
                player = p;
                track = t;
            }
        }
        const QString prevPlayerPath = m_playerPath;
        const bool prevPlayerPlaying = m_playerPlaying;
        const QString prevTitle = m_title;
        const QString prevArtist = m_artist;
        const QString prevAlbum = m_album;
        const qint64 prevDuration = m_duration;
        const qint64 prevPosition = trackPosition();

        m_playerPath = playerPath;
        m_playerPlaying = player.value(QStringLiteral("Status")).toString() == QLatin1String("playing");
        if (!playerPath.isEmpty() && track.value(QStringLiteral("Title")).toString() != m_title)
            qInfo("BT-Player %s: Titel '%s' (Felder: %s)", qPrintable(playerPath),
                  qPrintable(track.value(QStringLiteral("Title")).toString()),
                  qPrintable(track.keys().join(QLatin1Char(','))));
        m_title = track.value(QStringLiteral("Title")).toString();
        m_artist = track.value(QStringLiteral("Artist")).toString();
        m_album = track.value(QStringLiteral("Album")).toString();
        m_duration = track.value(QStringLiteral("Duration")).toLongLong();

        // Albumbild: Handy bietet BIP auf "ObexPort" an, das Bild steckt im Track als "ImgHandle"
        if (playerPath.isEmpty()) {
            m_obexPorts.clear();
            m_obexPortPending.clear();
            updateCover(QString(), 0, QString());
        } else {
            const QString devPath = player.value(QStringLiteral("Device")).value<QDBusObjectPath>().path();
            const QString addr = devPath.section(QLatin1Char('/'), -1).mid(4).replace(QLatin1Char('_'), QLatin1Char(':'));
            const QString imgHandle = track.value(QStringLiteral("ImgHandle")).toString();
            const QVariant portVar = player.value(QStringLiteral("ObexPort"));
            quint16 obexPort = portVar.isValid() ? quint16(portVar.toUInt()) : m_obexPorts.value(playerPath, 0);
            if (portVar.isValid())
                m_obexPorts.insert(playerPath, obexPort);
            else if (obexPort == 0 && !m_obexPortPending.contains(playerPath)) {
                m_obexPortPending.insert(playerPath);
                QDBusMessage getPort = QDBusMessage::createMethodCall(kBluez, playerPath, kPropsIf, QStringLiteral("Get"));
                getPort << kPlayerIf << QStringLiteral("ObexPort");
                auto *pw = new QDBusPendingCallWatcher(bus().asyncCall(getPort, 2000), this);
                connect(pw, &QDBusPendingCallWatcher::finished, this, [this, pw, playerPath] {
                    pw->deleteLater();
                    m_obexPortPending.remove(playerPath);
                    QDBusPendingReply<QDBusVariant> r = *pw;
                    if (!r.isError()) {
                        const quint16 p = quint16(r.value().variant().toUInt());
                        m_obexPorts.insert(playerPath, p);
                        if (p > 0 && playerPath == m_playerPath)
                            m_refreshTimer.start();
                    }
                });
            }
            updateCover(addr, obexPort, imgHandle);
        }

        // BlueZ liefert "Position" hochgerechnet aus dem letzten Wert vom Handy. Nur
        // übernehmen, wenn das Handy wirklich etwas Neues gemeldet hat (Position,
        // Titel- oder Play/Pause-Wechsel); sonst zählt die App selbst weiter, damit
        // ein lokaler Sprung (Zurück = Titelanfang) nicht überschrieben wird.
        const bool posUpdated = m_positionFresh || m_title != m_positionTrack || m_playerPlaying != m_positionPlaying;
        if (posUpdated) {
            m_position = player.value(QStringLiteral("Position")).toLongLong();
            m_positionClock.restart();
        } else {
            m_position = prevPosition;
            m_positionClock.restart();
        }
        m_positionFresh = false;
        m_positionTrack = m_title;
        m_positionPlaying = m_playerPlaying;
        if (m_playerPlaying) {
            if (!m_positionTimer.isActive())
                m_positionTimer.start();
        } else {
            m_positionTimer.stop();
        }
        const bool playerDiff = (m_playerPath != prevPlayerPath) || (m_playerPlaying != prevPlayerPlaying)
                                || (m_title != prevTitle) || (m_artist != prevArtist)
                                || (m_album != prevAlbum) || (m_duration != prevDuration);
        if (playerDiff)
            emit playerChanged();
        if (posUpdated || playerDiff || trackPosition() != prevPosition)
            emit positionChanged();

        // ---- A2DP-Stream (bluez-alsa-Transport) ------------------------------------
        QString streaming;
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (!it->contains(kTransportIf))
                continue;
            const QVariantMap t = it->value(kTransportIf);
            if (t.value(QStringLiteral("State")).toString() == QLatin1String("idle"))
                continue;
            const QString devPath = t.value(QStringLiteral("Device")).value<QDBusObjectPath>().path();
            const QString addr = devPath.section(QLatin1Char('/'), -1).mid(4).replace(QLatin1Char('_'), QLatin1Char(':'));
            if (musicAllowed(addr))
                streaming = addr;
        }
        if (streaming != m_streamingAddress) {
            if (!m_streamingAddress.isEmpty())
                emit musicStreamChanged(m_streamingAddress, false);
            m_streamingAddress = streaming;
            if (!streaming.isEmpty())
                emit musicStreamChanged(streaming, true);
        }

        if (!m_reconnectStarted && m_available && m_powered) {
            m_reconnectStarted = true;
            startReconnect();
        }

        if (m_refreshQueued) {
            m_refreshQueued = false;
            m_refreshTimer.start();
        }
    });
}

qint64 BluetoothManager::trackPosition() const
{
    qint64 pos = m_position;
    if (m_playerPlaying && m_positionClock.isValid())
        pos += m_positionClock.elapsed();
    return m_duration > 0 ? qMin(pos, m_duration) : pos;
}

// ---- Wiederverbinden beim Start ---------------------------------------------
// Die gekoppelten Handys werden in der Reihenfolge "zuletzt verbunden" je
// ~12 s angefragt, mehrere Runden lang, bis eines verbunden ist.
void BluetoothManager::startReconnect()
{
    if (!m_connectedName.isEmpty())
        return;
    m_reconnectQueue.clear();
    for (const QVariant &v : std::as_const(m_devices))
        m_reconnectQueue.append(v.toMap().value(QStringLiteral("path")).toString());
    if (m_reconnectQueue.isEmpty())
        return;
    m_reconnectRounds = 0;
    reconnectStep();
}

void BluetoothManager::reconnectStep()
{
    if (!m_connectedName.isEmpty() || m_reconnectQueue.isEmpty()) {
        m_reconnectName.clear();
        emit devicesChanged();
        return;
    }
    const int index = m_reconnectRounds % m_reconnectQueue.size();
    if (m_reconnectRounds >= kReconnectRounds * m_reconnectQueue.size()) {
        m_reconnectName.clear();
        emit devicesChanged();
        return;
    }
    const QString path = m_reconnectQueue.at(index);
    for (const QVariant &v : std::as_const(m_devices)) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == path)
            m_reconnectName = d.value(QStringLiteral("name")).toString();
    }
    ++m_reconnectRounds;
    connectDevice(path);
    emit devicesChanged();
    m_reconnectTimer.start(kReconnectAttemptMs);
}

void BluetoothManager::connectDevice(const QString &path)
{
    m_disconnecting.remove(path);
    QStringList blocked = m_store.value(QStringLiteral("blocked")).toStringList();
    if (blocked.removeAll(path) > 0) {
        m_store.setValue(QStringLiteral("blocked"), blocked);
        m_store.sync();
        m_connecting.insert(path);
        emit devicesChanged();
        // erst entsperren, dann verbinden (Abbruch bei Fehler oder zwischenzeitlichem Trennen)
        setBlocked(path, false, [this, path](bool ok) {
            if (!ok || !m_connecting.contains(path) || m_disconnecting.contains(path)) {
                if (m_connecting.remove(path))
                    m_refreshTimer.start();
                return;
            }
            connectDevice(path);
        });
        return;
    }
    m_connecting.insert(path);
    QTimer::singleShot(30000, this, [this, path] {
        if (m_connecting.remove(path))
            m_refreshTimer.start();
    });
    emit devicesChanged();
    QString address;
    for (const QVariant &v : std::as_const(m_devices)) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == path)
            address = d.value(QStringLiteral("address")).toString();
    }
    const bool phone = address.isEmpty() || profileEnabled(address, QStringLiteral("phone"));
    const bool music = address.isEmpty() || profileEnabled(address, QStringLiteral("music"));
    if (phone && music) {
        asyncCall(path, kDeviceIf, QStringLiteral("Connect"));
        return;
    }
    // nur die gewünschten Dienste verbinden
    if (phone)
        asyncCall(path, kDeviceIf, QStringLiteral("ConnectProfile"), {kHfpAg});
    if (music)
        asyncCall(path, kDeviceIf, QStringLiteral("ConnectProfile"), {kA2dpSrc});
    if (!phone && !music) // nur Android Auto: Handy baut die Verbindung selbst auf
        asyncCall(path, kDeviceIf, QStringLiteral("Connect"));
}

void BluetoothManager::disconnectDevice(const QString &path)
{
    // Nur "Disconnect" reicht nicht: viele Handys (v. a. mit Android Auto)
    // verbinden sich sofort wieder, und das Abbauen der einzelnen Dienste kann
    // lange dauern. "Blocked" trennt sofort und hält das Handy fern, bis es hier
    // wieder verbunden wird (oder bis zum nächsten Start).
    m_connecting.remove(path);
    m_disconnecting.insert(path);
    QStringList blocked = m_store.value(QStringLiteral("blocked")).toStringList();
    if (!blocked.contains(path))
        blocked << path;
    m_store.setValue(QStringLiteral("blocked"), blocked);
    m_store.sync();
    if (m_reconnectQueue.contains(path))
        m_reconnectQueue.removeAll(path);
    setBlocked(path, true);
    asyncCall(path, kDeviceIf, QStringLiteral("Disconnect"));
    emit disconnectRequested(path);
    emit devicesChanged();
    // Notbremse: Anzeige nicht ewig auf "Trennt …" lassen
    QTimer::singleShot(15000, this, [this, path] {
        if (m_disconnecting.remove(path))
            m_refreshTimer.start();
    });
}

void BluetoothManager::setBlocked(const QString &path, bool blocked, std::function<void(bool)> then)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(kBluez, path, kPropsIf, QStringLiteral("Set"));
    msg << kDeviceIf << QStringLiteral("Blocked") << QVariant::fromValue(QDBusVariant(blocked));
    auto *watcher = new QDBusPendingCallWatcher(bus().asyncCall(msg, 10000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, path, blocked, then] {
        watcher->deleteLater();
        QDBusPendingReply<void> reply = *watcher;
        const bool ok = !reply.isError();
        if (!ok)
            qWarning("Bluetooth: Blocked=%d für %s fehlgeschlagen: %s",
                     blocked ? 1 : 0, qPrintable(path), qPrintable(reply.error().message()));
        if (then)
            then(ok);
    });
}

void BluetoothManager::removeDevice(const QString &path)
{
    QString address;
    for (const QVariant &v : std::as_const(m_devices)) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == path) {
            address = d.value(QStringLiteral("address")).toString();
            break;
        }
    }
    if (address.isEmpty())
        address = path.section(QLatin1Char('/'), -1).mid(4).replace(QLatin1Char('_'), QLatin1Char(':'));
    if (!address.isEmpty()) {
        const QString cache = AppSettings::dataDir() + QStringLiteral("/contacts-")
                              + QString(address).remove(QLatin1Char(':')) + QStringLiteral(".vcf");
        QFile::remove(cache);
    }
    if (!m_adapterPath.isEmpty())
        asyncCall(m_adapterPath, kAdapterIf, QStringLiteral("RemoveDevice"), {QVariant::fromValue(QDBusObjectPath(path))});
}

void BluetoothManager::playerCommand(const QString &command)
{
    static const QStringList allowed = {QStringLiteral("Play"), QStringLiteral("Pause"), QStringLiteral("Next"),
                                        QStringLiteral("Previous")};
    if (m_playerPath.isEmpty() || !allowed.contains(command))
        return;
    // "Zurück" nach den ersten Sekunden startet den Titel neu. Viele Handys melden
    // das nicht -> Balken selbst auf 0 setzen. Wechselt doch der Titel, kommt die
    // echte Position mit dem neuen Titel.
    if (command == QLatin1String("Previous") && trackPosition() > 3000) {
        m_position = 0;
        m_positionClock.restart();
        emit positionChanged();
    }
    asyncCall(m_playerPath, kPlayerIf, command);
    // Position kurz danach erneut übernehmen (falls das Handy sie meldet)
    QTimer::singleShot(1500, this, [this] { m_refreshTimer.start(); });
}

void BluetoothManager::onPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
{
    if (iface == kPlayerIf && changed.contains(QStringLiteral("Position")))
        m_positionFresh = true;
}

void BluetoothManager::setAdapterProperty(const QString &name, const QVariant &value)
{
    if (m_adapterPath.isEmpty())
        return;
    asyncCall(m_adapterPath, kPropsIf, QStringLiteral("Set"), {kAdapterIf, name, QVariant::fromValue(QDBusVariant(value))});
}

void BluetoothManager::setPairingMode(bool on)
{
    if (on == m_pairingMode)
        return;
    m_pairingMode = on;
    setAdapterProperty(QStringLiteral("Pairable"), on);
    setAdapterProperty(QStringLiteral("Discoverable"), on);
    if (on)
        m_pairingTimer.start();
    else
        m_pairingTimer.stop();
    emit stateChanged();
}

bool BluetoothManager::acceptPairing(const QString &devicePath, const QString &passkey)
{
    if (!m_pairingMode)
        return false;
    QString name = devicePath.section(QLatin1Char('/'), -1).mid(4).replace(QLatin1Char('_'), QLatin1Char(':'));
    for (const QVariant &v : std::as_const(m_devices)) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == devicePath)
            name = d.value(QStringLiteral("name")).toString();
    }
    m_pairingRequest = passkey.isEmpty() ? name : tr("%1 · %2").arg(name, passkey);
    emit pairingRequestChanged();
    QTimer::singleShot(30000, this, &BluetoothManager::clearPairingRequest);
    return true;
}

void BluetoothManager::clearPairingRequest()
{
    if (m_pairingRequest.isEmpty())
        return;
    m_pairingRequest.clear();
    emit pairingRequestChanged();
}

// ---- Albumbild (AVRCP Cover Art über obexd/BIP) -----------------------------
void BluetoothManager::setCover(const QUrl &url)
{
    if (url == m_coverUrl)
        return;
    // altes Bild aus /run entfernen
    if (m_coverUrl.isLocalFile())
        QFile::remove(m_coverUrl.toLocalFile());
    m_coverUrl = url;
    emit coverChanged();
}

void BluetoothManager::closeCoverSession()
{
    ++m_coverSerial; // laufende Cover-Transfers als veraltet markieren
    if (!m_coverSession.isEmpty()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"),
                                                          QStringLiteral("org.bluez.obex.Client1"),
                                                          QStringLiteral("RemoveSession"));
        msg << QVariant::fromValue(QDBusObjectPath(m_coverSession));
        obexBus().asyncCall(msg);
    }
    m_coverSession.clear();
    m_coverDevice.clear();
    m_coverHandle.clear();
}

void BluetoothManager::updateCover(const QString &deviceAddress, quint16 obexPort, const QString &imageHandle)
{
    if (deviceAddress.isEmpty() || obexPort == 0) {
        closeCoverSession();
        setCover({});
        return;
    }
    if (m_coverDevice != deviceAddress) {
        closeCoverSession();
        m_coverSessionFails = 0;
    }

    // 1. BIP-Verbindung zum Handy. Erst danach liefert BlueZ "ImgHandle" im Track.
    if (m_coverSession.isEmpty()) {
        QDBusConnection bus = obexBus();
        if (m_coverSessionPending || !bus.isConnected())
            return;
        m_coverSessionPending = true;
        m_coverDevice = deviceAddress;
        QDBusMessage msg = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"),
                                                          QStringLiteral("org.bluez.obex.Client1"),
                                                          QStringLiteral("CreateSession"));
        msg << deviceAddress
            << QVariantMap{{QStringLiteral("Target"), QStringLiteral("bip-avrcp")},
                           {QStringLiteral("PSM"), QVariant::fromValue<quint16>(obexPort)}};
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 15000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, deviceAddress] {
            watcher->deleteLater();
            m_coverSessionPending = false;
            QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            if (reply.isError()) {
                qWarning("Albumbild: BIP-Sitzung fehlgeschlagen: %s", qPrintable(reply.error().message()));
                // Direkt nach dem Verbinden ist das Handy oft noch nicht bereit -> erneut versuchen
                if (++m_coverSessionFails <= 5)
                    QTimer::singleShot(3000, this, [this] { m_refreshTimer.start(); });
                return;
            }
            m_coverSessionFails = 0;
            const QString sessionPath = reply.value().path();
            if (m_coverDevice != deviceAddress) {
                // Inzwischen anderes Handy oder getrennt -> verwaiste Sitzung sofort schließen
                QDBusMessage rm = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"),
                                                                 QStringLiteral("org.bluez.obex.Client1"),
                                                                 QStringLiteral("RemoveSession"));
                rm << QVariant::fromValue(QDBusObjectPath(sessionPath));
                obexBus().asyncCall(rm);
                return;
            }
            qInfo("Albumbild: BIP-Sitzung zu %s offen", qPrintable(deviceAddress));
            m_coverSession = sessionPath;
            m_refreshTimer.start(); // Track neu lesen, jetzt mit ImgHandle
        });
        return;
    }

    // 2. Bild zum aktuellen Titel laden (Vorschaubild genügt, ~200x200 JPEG)
    if (imageHandle.isEmpty()) {
        ++m_coverSerial;
        m_coverHandle.clear();
        setCover({});
        return;
    }
    if (imageHandle == m_coverHandle)
        return;
    m_coverHandle = imageHandle;

    // Keine Daten vom Handy (imageHandle) in den Dateinamen übernehmen (Pfad-Traversal vermeiden)
    const int serial = ++m_coverSerial;
    const QString file = QStringLiteral("/run/ralliart/cover-%1.jpg").arg(serial);
    m_inflightCoverFiles.insert(file);
    QDBusMessage msg = QDBusMessage::createMethodCall(kObex, m_coverSession, QStringLiteral("org.bluez.obex.Image1"),
                                                      QStringLiteral("GetThumbnail"));
    msg << file << imageHandle;
    auto *watcher = new QDBusPendingCallWatcher(obexBus().asyncCall(msg, 10000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, file, imageHandle, serial] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            m_inflightCoverFiles.remove(file);
            QFile::remove(file);
            qWarning("Albumbild: Laden fehlgeschlagen: %s", qPrintable(reply.errorMessage()));
            // Sitzung vermutlich tot (Handy getrennt/neu verbunden) -> neu aufbauen
            if (serial == m_coverSerial && imageHandle == m_coverHandle) {
                const QString dev = m_coverDevice;
                closeCoverSession();
                m_coverDevice = dev;
                QTimer::singleShot(1000, this, [this] { m_refreshTimer.start(); });
            }
            return;
        }
        // Die Übertragung läuft asynchron (Transfer1) -> asynchron auf "complete" pollen
        const QString transfer = reply.arguments().constFirst().value<QDBusObjectPath>().path();
        auto tries = std::make_shared<int>(0);
        auto pollStep = std::make_shared<std::function<void()>>();
        std::weak_ptr<std::function<void()>> weakPoll = pollStep;
        *pollStep = [this, transfer, file, imageHandle, serial, tries, weakPoll] {
            if (serial != m_coverSerial || imageHandle != m_coverHandle) {
                m_inflightCoverFiles.remove(file);
                QFile::remove(file);
                return;
            }
            auto keepAlive = weakPoll.lock();
            if (!keepAlive)
                return;
            QDBusMessage get = QDBusMessage::createMethodCall(kObex, transfer, kPropsIf, QStringLiteral("Get"));
            get << QStringLiteral("org.bluez.obex.Transfer1") << QStringLiteral("Status");
            auto *tw = new QDBusPendingCallWatcher(obexBus().asyncCall(get, 2000), this);
            connect(tw, &QDBusPendingCallWatcher::finished, this,
                    [this, tw, file, imageHandle, serial, tries, keepAlive] {
                tw->deleteLater();
                QDBusPendingReply<QDBusVariant> r = *tw;
                QString status;
                bool done = false;
                bool failed = false;
                if (r.isError()) {
                    // Das Transfer-Objekt verschwindet nach Abschluss (UnknownObject)
                    if (r.error().name() == QLatin1String("org.freedesktop.DBus.Error.UnknownObject")
                        && QFileInfo(file).size() > 0)
                        done = true;
                    else
                        failed = true;
                } else {
                    status = r.value().variant().toString();
                    if (status == QLatin1String("complete"))
                        done = QFileInfo(file).size() > 0;
                    else if (status == QLatin1String("error"))
                        failed = true;
                }
                if (done || failed || ++*tries > 60) {
                    m_inflightCoverFiles.remove(file);
                    if (done && serial == m_coverSerial && imageHandle == m_coverHandle)
                        setCover(QUrl::fromLocalFile(file));
                    else
                        QFile::remove(file);
                    return;
                }
                QTimer::singleShot(150, this, [keepAlive] { (*keepAlive)(); });
            });
        };
        QTimer::singleShot(150, this, [pollStep] { (*pollStep)(); });
    });
}
