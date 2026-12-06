#pragma once

#include <QByteArray>
#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QVariantMap>

#include <functional>

class QDBusServiceWatcher;
class QSocketNotifier;

// Wireless Android Auto, Schritt 1: Bluetooth-RFCOMM-Handshake.
// Das gekoppelte Handy verbindet sich mit dem AA-Wireless-Profil
// (UUID 4de17a00-52cb-11e6-bdf4-0800200c9a66). Wir teilen ihm IP/Port sowie
// SSID/Passwort des Pi-Access-Points mit (S60wifiap). Danach verbindet sich
// das Handy per WLAN und oeffnet die eigentliche AA-Sitzung per TCP.
class WirelessBootstrap : public QObject
{
    Q_OBJECT
public:
    WirelessBootstrap(quint16 tcpPort, QObject *parent = nullptr);
    ~WirelessBootstrap() override;

    bool start();
    // Entscheidet pro Handy (BlueZ-Gerätepfad), ob Android Auto kabellos erlaubt ist
    void setDeviceFilter(std::function<bool(const QString &devicePath)> filter) { m_filter = std::move(filter); }

    // vom D-Bus-Adapter aufgerufen
    void newConnection(const QString &device, int fd);
    void disconnectDevice();
    // BlueZ-Pfad des Handys, das zuletzt kabelloses Android Auto gestartet hat
    QString lastDevice() const { return m_lastDevice; }

signals:
    void statusChanged(const QString &text);
    void deviceStarted(const QString &device);

private:
    void onReadable();
    void handleMessage(quint16 id, const QByteArray &payload);
    void send(quint16 id, const std::string &payload);
    QVariantMap readApConfig() const;

    quint16 m_port;
    QString m_lastDevice;
    std::function<bool(const QString &)> m_filter;
    QObject *m_host = nullptr;
    QDBusServiceWatcher *m_bluezWatcher = nullptr;
    bool m_objectRegistered = false;
    bool m_started = false;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QByteArray m_rx;
};

class BluezProfileAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Profile1")
public:
    BluezProfileAdaptor(QObject *host, WirelessBootstrap *bootstrap)
        : QDBusAbstractAdaptor(host), m_bootstrap(bootstrap) {}

public slots:
    void Release() {}
    void NewConnection(const QDBusObjectPath &device, const QDBusUnixFileDescriptor &fd, const QVariantMap &);
    void RequestDisconnection(const QDBusObjectPath &) { m_bootstrap->disconnectDevice(); }

private:
    WirelessBootstrap *m_bootstrap;
};
