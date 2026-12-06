#include "core/AppSettings.h"

#include <QDir>
#include <QMetaProperty>
#include <QMetaType>
#include <QStandardPaths>

QString AppSettings::dataDir()
{
    static const QString dir = [] {
        QString d = qEnvironmentVariable("RHU_DATA_DIR");
        if (d.isEmpty())
            d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (d.isEmpty())
            d = QDir::tempPath() + QStringLiteral("/ralliart");
        QDir().mkpath(d);
        return d;
    }();
    return dir;
}

AppSettings::AppSettings(QObject *parent)
    : QObject(parent)
    , m_store(dataDir() + QStringLiteral("/ralliart.conf"), QSettings::IniFormat)
{
    // Alle eigenen Properties generisch laden; fehlende Werte behalten den Default.
    const QMetaObject *mo = metaObject();
    m_loading = true;
    for (int i = mo->propertyOffset(); i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        const QString key = QLatin1String(p.name());
        if (!m_store.contains(key))
            continue;
        QVariant val = m_store.value(key);
        if (p.metaType() == QMetaType::fromType<QString>()
            && val.metaType() == QMetaType::fromType<QStringList>()) {
            val = val.toStringList().join(QLatin1Char(','));
        }
        p.write(this, val);
    }

    // Geladene Werte auf gültige Bereiche / Aufzählungen begrenzen
    brightness = qBound(5, brightness, 100);
    nightBrightness = qBound(5, nightBrightness, 100);
    volume = qBound(0, volume, 100);
    shutdownDelay = qBound(0, shutdownDelay, 120);
    aaDpi = qBound(100, aaDpi, 240);

    if (nightMode != QLatin1String("auto") && nightMode != QLatin1String("day") && nightMode != QLatin1String("night"))
        nightMode = QStringLiteral("auto");
    if (cameraNorm != QLatin1String("auto") && cameraNorm != QLatin1String("PAL") && cameraNorm != QLatin1String("NTSC"))
        cameraNorm = QStringLiteral("auto");
    if (aaResolution != QLatin1String("800x480") && aaResolution != QLatin1String("1280x720") && aaResolution != QLatin1String("1920x1080"))
        aaResolution = QStringLiteral("1280x720");

    m_loading = false;

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, &AppSettings::save);
    connect(this, &AppSettings::changed, this, [this] {
        if (!m_loading)
            m_saveTimer.start();
    });
}

AppSettings::~AppSettings()
{
    if (m_saveTimer.isActive()) {
        m_saveTimer.stop();
        save();
    }
}

void AppSettings::save()
{
    if (m_loading)
        return;
    const QMetaObject *mo = metaObject();
    for (int i = mo->propertyOffset(); i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        m_store.setValue(QLatin1String(p.name()), p.read(this));
    }
    m_store.sync();
}
