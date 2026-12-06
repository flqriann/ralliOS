#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusMessage>
#include <QDBusObjectPath>

#include <functional>

class BluetoothManager;

// org.bluez.Agent1: Kopplungsanfragen nur im Kopplungsmodus annehmen.
// Bei numerischem Vergleich wird die Zahl in der UI angezeigt und automatisch
// bestaetigt (das Handy fragt den Nutzer ohnehin selbst).
class BluezAgent : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    BluezAgent(QObject *host, BluetoothManager *manager,
               std::function<bool()> pairingAllowed,
               std::function<bool(const QString &devicePath)> devicePaired);

    static constexpr const char *kPath = "/ralliart/agent";

public slots:
    void Release() {}
    QString RequestPinCode(const QDBusObjectPath &device, const QDBusMessage &msg);
    uint RequestPasskey(const QDBusObjectPath &device, const QDBusMessage &msg);
    void DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort entered);
    void DisplayPinCode(const QDBusObjectPath &device, const QString &pincode);
    void RequestConfirmation(const QDBusObjectPath &device, uint passkey, const QDBusMessage &msg);
    void RequestAuthorization(const QDBusObjectPath &device, const QDBusMessage &msg);
    void AuthorizeService(const QDBusObjectPath &device, const QString &uuid, const QDBusMessage &msg);
    void Cancel();

private:
    bool check(const QDBusObjectPath &device, const QString &passkey, const QDBusMessage &msg);

    BluetoothManager *m_manager;
    std::function<bool()> m_pairingAllowed;
    std::function<bool(const QString &)> m_devicePaired;
};
