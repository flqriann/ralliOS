#include "bluetooth/BluezAgent.h"

#include "bluetooth/BluetoothManager.h"

#include <QDBusConnection>

BluezAgent::BluezAgent(QObject *host, BluetoothManager *manager,
                       std::function<bool()> pairingAllowed,
                       std::function<bool(const QString &devicePath)> devicePaired)
    : QDBusAbstractAdaptor(host)
    , m_manager(manager)
    , m_pairingAllowed(std::move(pairingAllowed))
    , m_devicePaired(std::move(devicePaired))
{
}

bool BluezAgent::check(const QDBusObjectPath &device, const QString &passkey, const QDBusMessage &msg)
{
    if (m_pairingAllowed && m_pairingAllowed() && m_manager->acceptPairing(device.path(), passkey))
        return true;
    // Ablehnen: Fehlerantwort statt normaler Rueckgabe
    msg.setDelayedReply(true);
    QDBusConnection::systemBus().send(
        msg.createErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("Kopplungsmodus aus")));
    return false;
}

QString BluezAgent::RequestPinCode(const QDBusObjectPath &device, const QDBusMessage &msg)
{
    check(device, QStringLiteral("0000"), msg);
    return QStringLiteral("0000");
}

uint BluezAgent::RequestPasskey(const QDBusObjectPath &device, const QDBusMessage &msg)
{
    check(device, QString(), msg);
    return 0;
}

void BluezAgent::DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort)
{
    if (m_pairingAllowed && m_pairingAllowed())
        m_manager->acceptPairing(device.path(), QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0')));
}

void BluezAgent::DisplayPinCode(const QDBusObjectPath &device, const QString &pincode)
{
    if (m_pairingAllowed && m_pairingAllowed())
        m_manager->acceptPairing(device.path(), pincode);
}

void BluezAgent::RequestConfirmation(const QDBusObjectPath &device, uint passkey, const QDBusMessage &msg)
{
    check(device, QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0')), msg);
}

void BluezAgent::RequestAuthorization(const QDBusObjectPath &device, const QDBusMessage &msg)
{
    check(device, QString(), msg);
}

void BluezAgent::AuthorizeService(const QDBusObjectPath &device, const QString &, const QDBusMessage &msg)
{
    // Profile (A2DP, HFP, AA-Wireless) nur für bereits gekoppelte Geräte erlauben
    if (m_devicePaired && m_devicePaired(device.path()))
        return;
    msg.setDelayedReply(true);
    QDBusConnection::systemBus().send(
        msg.createErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("Gerät nicht gekoppelt")));
}

void BluezAgent::Cancel()
{
    m_manager->clearPairingRequest();
}
