// Platzhalter für Builds ohne BlueZ (Desktop-Entwicklung): Demo-Handys und
// eine laufende Demo-Wiedergabe, damit sich die Oberfläche testen lässt.
#include "bluetooth/BluetoothManager.h"

#include "core/AppSettings.h"

#include <QDir>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>

namespace {
QVariantMap demoPhone(const QString &name, const QString &address, bool connected, bool apple, int recent)
{
    return {
        {QStringLiteral("path"), QStringLiteral("/demo/") + QString(address).remove(QLatin1Char(':'))},
        {QStringLiteral("name"), name},
        {QStringLiteral("address"), address},
        {QStringLiteral("connected"), connected},
        {QStringLiteral("connecting"), false},
        {QStringLiteral("disconnecting"), false},
        {QStringLiteral("recentIndex"), recent},
        {QStringLiteral("hasPhone"), true},
        {QStringLiteral("hasMusic"), true},
        {QStringLiteral("hasAndroidAuto"), !apple},
        {QStringLiteral("hasCarPlay"), apple},
        {QStringLiteral("usePhone"), true},
        {QStringLiteral("useMusic"), true},
        {QStringLiteral("useAndroidAuto"), !apple},
    };
}
} // namespace

BluetoothManager::BluetoothManager(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_store(AppSettings::dataDir() + QStringLiteral("/bluetooth.conf"), QSettings::IniFormat)
{
    m_available = true;
    m_adapterName = QStringLiteral("Ralliart Colt");
    m_devices = {demoPhone(QStringLiteral("Pixel 8"), QStringLiteral("AA:BB:CC:00:00:01"), true, false, 0),
                 demoPhone(QStringLiteral("iPhone 15"), QStringLiteral("AA:BB:CC:00:00:02"), false, true, 1)};
    m_connectedName = QStringLiteral("Pixel 8");
    m_playerPath = QStringLiteral("/demo/player");
    m_playerPlaying = true;
    m_title = QStringLiteral("Midnight City");
    m_artist = QStringLiteral("M83");
    m_album = QStringLiteral("Hurry Up, We're Dreaming");
    m_duration = 243000;
    m_position = 97000;
    m_positionClock.start();
    m_positionTimer.setInterval(1000);
    connect(&m_positionTimer, &QTimer::timeout, this, &BluetoothManager::positionChanged);
    m_positionTimer.start();
    // Demo-Albumbild (so sieht es aus, wenn das Handy eines schickt)
    {
        QImage img(300, 300, QImage::Format_RGB32);
        QPainter p(&img);
        QLinearGradient g(0, 0, 300, 300);
        g.setColorAt(0, QColor(40, 30, 120));
        g.setColorAt(0.55, QColor(200, 60, 140));
        g.setColorAt(1, QColor(250, 180, 90));
        p.fillRect(img.rect(), g);
        p.setPen(QColor(255, 255, 255, 220));
        p.setFont(QFont(QStringLiteral("Inter"), 40, QFont::Bold));
        p.drawText(img.rect().adjusted(0, 0, 0, -20), Qt::AlignHCenter | Qt::AlignBottom, QStringLiteral("M83"));
        p.end();
        const QString file = QDir::temp().filePath(QStringLiteral("ralliart-demo-cover.png"));
        img.save(file);
        m_coverUrl = QUrl::fromLocalFile(file);
    }
    // Demo: Benachrichtigung kurz nach dem Start
    QTimer::singleShot(2200, this, [this] { emit phoneConnected(QStringLiteral("Pixel 8")); });
}

BluetoothManager::~BluetoothManager() = default;

qint64 BluetoothManager::trackPosition() const
{
    const qint64 pos = m_position + (m_playerPlaying ? m_positionClock.elapsed() : 0);
    return m_duration > 0 ? pos % m_duration : pos;
}

void BluetoothManager::setPairingMode(bool on)
{
    m_pairingMode = on;
    emit stateChanged();
}

void BluetoothManager::setProfileEnabled(const QString &path, const QString &profile, bool enabled)
{
    static const QHash<QString, QString> keys = {{QStringLiteral("phone"), QStringLiteral("usePhone")},
                                                 {QStringLiteral("music"), QStringLiteral("useMusic")},
                                                 {QStringLiteral("androidauto"), QStringLiteral("useAndroidAuto")}};
    for (QVariant &v : m_devices) {
        QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == path && keys.contains(profile)) {
            d.insert(keys.value(profile), enabled);
            v = d;
        }
    }
    emit devicesChanged();
}

void BluetoothManager::playerCommand(const QString &command)
{
    static const QStringList allowed = {QStringLiteral("Play"), QStringLiteral("Pause"), QStringLiteral("Next"),
                                        QStringLiteral("Previous")};
    if (!allowed.contains(command))
        return;
    if (command == QLatin1String("Play") || command == QLatin1String("Pause")) {
        m_position = trackPosition();
        m_positionClock.restart();
        m_playerPlaying = command == QLatin1String("Play");
    } else {
        m_position = 0;
        m_positionClock.restart();
    }
    emit playerChanged();
    emit positionChanged();
}

void BluetoothManager::connectDevice(const QString &) {}
void BluetoothManager::disconnectDevice(const QString &) {}
void BluetoothManager::removeDevice(const QString &) {}
bool BluetoothManager::androidAutoAllowed(const QString &devicePath) const
{
    for (const QVariant &v : m_devices) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("path")).toString() == devicePath)
            return d.value(QStringLiteral("useAndroidAuto")).toBool();
    }
    return false;
}
bool BluetoothManager::musicAllowed(const QString &address) const
{
    for (const QVariant &v : m_devices) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("address")).toString() == address)
            return d.value(QStringLiteral("useMusic")).toBool();
    }
    return false;
}
bool BluetoothManager::acceptPairing(const QString &, const QString &) { return false; }
void BluetoothManager::clearPairingRequest() {}
void BluetoothManager::init() {}
void BluetoothManager::refresh() {}
void BluetoothManager::setAdapterProperty(const QString &, const QVariant &) {}
void BluetoothManager::startReconnect() {}
void BluetoothManager::reconnectStep() {}
void BluetoothManager::enforceProfiles(const QString &, const QString &) {}
bool BluetoothManager::profileEnabled(const QString &, const QString &) const { return true; }
void BluetoothManager::rememberRecent(const QString &) {}
void BluetoothManager::updateCover(const QString &, quint16, const QString &) {}
void BluetoothManager::closeCoverSession() {}
void BluetoothManager::setCover(const QUrl &) {}
void BluetoothManager::setBlocked(const QString &, bool, std::function<void(bool)>) {}

void BluetoothManager::onPropertiesChanged(const QString &, const QVariantMap &, const QStringList &) {}
