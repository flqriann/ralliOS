#include "core/SystemControl.h"

#include "core/AppSettings.h"
#include "core/GpioInputs.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QNetworkInterface>
#include <QProcess>
#include <QSaveFile>

#ifdef Q_OS_LINUX
#include <sys/time.h>
#include <unistd.h>
#endif

namespace {
QByteArray readSysfs(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}

bool writeSysfs(const QString &path, const QByteArray &value)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(value) == value.size();
}

const QString kAmpLed = QStringLiteral("/sys/class/leds/amp-remote/brightness");
} // namespace

SystemControl::SystemControl(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_gpio(new GpioInputs(this))
{
    // Ohne Zündungs-Eingang (Desktop, Testaufbau) nie automatisch abschalten
    m_simulated = !m_gpio->available(GpioInputs::Ignition);
    m_ignition = m_simulated ? true : m_gpio->state(GpioInputs::Ignition);
    // Unbeschaltetes GPIO17 (Pull-up) liest sich wie "Zündung aus". Abgeschaltet
    // wird deshalb nur, wenn die Zündung seit dem Start mindestens einmal an war.
    m_ignitionSeen = m_ignition;
    m_reverse = m_gpio->state(GpioInputs::Reverse);
    m_lights = m_gpio->state(GpioInputs::Lights);

    connect(m_gpio, &GpioInputs::lineChanged, this, [this](GpioInputs::Line line, bool active) {
        switch (line) {
        case GpioInputs::Ignition: setIgnition(active); break;
        case GpioInputs::Reverse: setReverse(active); break;
        case GpioInputs::Lights: setLights(active); break;
        default: break;
        }
    });

    // Backlight (offizielles DSI-Display u. a.); HDMI-Displays haben meist keins
    const QStringList bl = QDir(QStringLiteral("/sys/class/backlight")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    if (!bl.isEmpty()) {
        m_backlightPath = QStringLiteral("/sys/class/backlight/") + bl.first();
        m_backlightMax = qMax(1, readSysfs(m_backlightPath + QStringLiteral("/max_brightness")).toInt());
    }

    connect(m_settings, &AppSettings::changed, this, [this] {
        updateNight();
        applyBrightness();
    });
    updateNight();
    applyBrightness();

    m_shutdownTimer.setInterval(1000);
    connect(&m_shutdownTimer, &QTimer::timeout, this, &SystemControl::tickShutdown);

    m_tempTimer.setInterval(5000);
    connect(&m_tempTimer, &QTimer::timeout, this, &SystemControl::readCpuTemperature);
    connect(&m_tempTimer, &QTimer::timeout, this, &SystemControl::readLanAddress);
    connect(&m_tempTimer, &QTimer::timeout, this, &SystemControl::readWifiApInfo);
    m_tempTimer.start();
    readCpuTemperature();
    readLanAddress();
    readWifiApInfo();

    // Uhrzeit regelmäßig sichern (Wiederherstellung beim Start: S11clock) und
    // erkennen, wann sie gültig wird (NTP, RTC, von Hand) – in den ersten 15 s
    // sekündlich prüfen, danach minütlich.
    m_clockValid = clockValid();
    m_clockTimer.setInterval(m_clockValid ? 60 * 1000 : 1000);
    connect(&m_clockTimer, &QTimer::timeout, this, [this] {
        const bool valid = clockValid();
        if (valid != m_clockValid) {
            m_clockValid = valid;
            emit clockChanged();
        }
        if (m_clockTimer.interval() < 60 * 1000) {
            if (m_clockValid || ++m_clockBootTicks >= 15)
                m_clockTimer.setInterval(60 * 1000);
            return;
        }
        if (++m_clockMinutes % 10 == 0)
            saveClock();
    });
    m_clockTimer.start();

    // Gegen Einschaltknacken: Verstärker (Remote, GPIO24) erst einschalten, wenn
    // die Soundkarte eingerichtet ist (S31audio meldet das mit audio-ready).
    // Spätestens nach 8 s trotzdem einschalten.
    m_ampTimer = new QTimer(this);
    m_ampTimer->setInterval(250);
    connect(m_ampTimer, &QTimer::timeout, this, [this] {
        if (QFile::exists(QStringLiteral("/run/ralliart/audio-ready")) || ++m_ampTicks > 32) {
            m_ampTimer->stop();
            m_ampTimer->deleteLater();
            m_ampTimer = nullptr;
            QTimer::singleShot(600, this, [this] {
                if (!m_poweringOff)
                    setAmplifier(true);
            });
        }
    });
    m_ampTimer->start();
}

bool SystemControl::clockValid() const
{
    return QDate::currentDate().year() >= 2024;
}

void SystemControl::writeRtc()
{
#ifdef Q_OS_LINUX
    if (m_hwclockBusy || !QFile::exists(QStringLiteral("/dev/rtc0")))
        return;
    auto *proc = new QProcess(this);
    m_hwclockBusy = true;
    auto done = [this, proc] {
        if (!m_hwclockBusy)
            return;
        m_hwclockBusy = false;
        proc->deleteLater();
    };
    connect(proc, &QProcess::finished, this, [done](int, QProcess::ExitStatus) { done(); });
    connect(proc, &QProcess::errorOccurred, this, [done, proc](QProcess::ProcessError) {
        if (proc->state() == QProcess::NotRunning)
            done();
    });
    proc->start(QStringLiteral("/sbin/hwclock"), {QStringLiteral("-w"), QStringLiteral("-u")});
#endif
}

void SystemControl::adjustClock(int deltaSeconds)
{
#ifdef Q_OS_LINUX
    timeval tv{};
    ::gettimeofday(&tv, nullptr);
    // Ungestellte Uhr (1970): erst auf ein sinnvolles Datum springen
    if (!clockValid())
        tv.tv_sec = QDateTime(QDate(2026, 1, 1), QTime(12, 0)).toSecsSinceEpoch();
    tv.tv_sec += deltaSeconds;
    if (::settimeofday(&tv, nullptr) == 0) {
        writeRtc();
        saveClock();
        m_clockValid = clockValid();
        emit clockChanged();
    }
#else
    Q_UNUSED(deltaSeconds)
    m_clockValid = clockValid();
    emit clockChanged();
#endif
}

void SystemControl::setClockFromGps(const QDateTime &utc)
{
    if (!utc.isValid() || utc.date().year() < 2024)
        return;
    const qint64 delta = utc.toSecsSinceEpoch() - QDateTime::currentSecsSinceEpoch();
    if (clockValid() && qAbs(delta) <= 2)
        return;
#ifdef Q_OS_LINUX
    timeval tv{};
    tv.tv_sec = utc.toSecsSinceEpoch();
    if (::settimeofday(&tv, nullptr) == 0) {
        qInfo("Uhr per GPS gestellt (%lld s)", static_cast<long long>(delta));
        writeRtc();
        saveClock();
        m_clockValid = clockValid();
        emit clockChanged();
    }
#endif
}

void SystemControl::saveClock()
{
    if (!clockValid())
        return;
    QSaveFile f(AppSettings::dataDir() + QStringLiteral("/clock"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QByteArray::number(QDateTime::currentSecsSinceEpoch()) + '\n');
        f.commit();
    }
}

void SystemControl::setIgnition(bool on)
{
    const bool changed = m_ignition != on;
    m_ignition = on;
    if (on) {
        m_ignitionSeen = true;
        cancelShutdown();
    } else if (m_ignitionSeen && !m_poweringOff && !m_shutdownTimer.isActive()) {
        const int delay = qMax(0, m_settings->shutdownDelay);
        if (delay == 0) {
            if (changed)
                emit ignitionChanged();
            powerOff();
            return;
        }
        m_countdown = delay;
        m_shutdownTimer.start();
        emit shutdownChanged();
    }
    if (changed)
        emit ignitionChanged();
}

void SystemControl::setReverse(bool on)
{
    if (m_reverse == on)
        return;
    m_reverse = on;
    emit reverseChanged();
}

void SystemControl::setLights(bool on)
{
    if (m_lights == on)
        return;
    m_lights = on;
    emit lightsChanged();
    updateNight();
    applyBrightness();
}

void SystemControl::updateNight()
{
    bool night = m_lights;
    if (m_settings->nightMode == QLatin1String("day"))
        night = false;
    else if (m_settings->nightMode == QLatin1String("night"))
        night = true;
    if (night != m_night) {
        m_night = night;
        emit nightChanged();
    }
}

void SystemControl::applyBrightness()
{
    if (m_backlightPath.isEmpty())
        return;
    const qint64 percent = qBound(5, m_night ? m_settings->nightBrightness : m_settings->brightness, 100);
    const qint64 raw = qMax<qint64>(1, percent * qint64(m_backlightMax) / 100);
    if (raw == m_lastBacklightRaw)
        return;
    if (writeSysfs(m_backlightPath + QStringLiteral("/brightness"), QByteArray::number(raw)))
        m_lastBacklightRaw = raw;
}

void SystemControl::tickShutdown()
{
    if (--m_countdown > 0) {
        emit shutdownChanged();
        return;
    }
    m_countdown = 0;
    m_shutdownTimer.stop();
    powerOff();
}

void SystemControl::cancelShutdown()
{
    if (!m_shutdownTimer.isActive())
        return;
    m_shutdownTimer.stop();
    m_countdown = 0;
    emit shutdownChanged();
}

void SystemControl::setAmplifier(bool on)
{
    writeSysfs(kAmpLed, on ? "1" : "0");
}

void SystemControl::powerOff()
{
    finalPowerAction(QStringLiteral("/sbin/poweroff"));
}

void SystemControl::reboot()
{
    finalPowerAction(QStringLiteral("/sbin/reboot"));
}

void SystemControl::finalPowerAction(const QString &command)
{
    if (m_poweringOff)
        return;
    m_shutdownTimer.stop();
    if (m_ampTimer) {
        m_ampTimer->stop();
        m_ampTimer->deleteLater();
        m_ampTimer = nullptr;
    }
    m_poweringOff = true;
    emit shutdownChanged();
    emit poweringOffChanged();
    emit aboutToPowerOff();
    saveClock();
    // Verstärker zuerst aus -> kein Knacken beim Abschalten
    setAmplifier(false);
    // Abschiedsanimation (PowerOffAnimation.qml, ~1,6 s) abwarten
    QTimer::singleShot(1700, this, [this, command] { executePowerAction(command); });
}

void SystemControl::executePowerAction(const QString &command)
{
#ifdef Q_OS_LINUX
    ::sync();
    if (!m_simulated && QFile::exists(command)) {
        // Boot-Logo im Framebuffer vor dem Beenden von Qt schwarz leeren,
        // damit nach DRM-Freigabe nicht wieder das statische Startlogo erscheint.
        if (QFile::exists(QStringLiteral("/usr/bin/ralliart-splash")))
            QProcess::execute(QStringLiteral("/usr/bin/ralliart-splash"), {QStringLiteral("--clear")});
        if (QProcess::startDetached(command, {})) {
            // Exit-Code 0: die Session-Schleife startet die App nicht neu
            QCoreApplication::exit(0);
            return;
        }
        qWarning("System: '%s' konnte nicht gestartet werden", qPrintable(command));
        m_poweringOff = false;
        emit poweringOffChanged();
        return;
    }
#endif
    qInfo("Simulation: %s", qPrintable(command));
    // Am PC: Oberfläche wieder zeigen
    QTimer::singleShot(1500, this, [this] {
        m_poweringOff = false;
        emit poweringOffChanged();
    });
}

void SystemControl::readCpuTemperature()
{
    const QByteArray raw = readSysfs(QStringLiteral("/sys/class/thermal/thermal_zone0/temp"));
    if (raw.isEmpty())
        return;
    bool ok = false;
    const double milli = raw.toDouble(&ok);
    if (!ok)
        return;
    const double temp = milli / 1000.0;
    if (temp != m_cpuTemp) {
        m_cpuTemp = temp;
        emit cpuTemperatureChanged();
    }
}

void SystemControl::readLanAddress()
{
    QString address;
    const QNetworkInterface eth = QNetworkInterface::interfaceFromName(QStringLiteral("eth0"));
    for (const QNetworkAddressEntry &entry : eth.addressEntries()) {
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol)
            address = entry.ip().toString();
    }
    if (address != m_lanAddress) {
        m_lanAddress = address;
        emit lanAddressChanged();
    }
}

void SystemControl::readWifiApInfo()
{
    QString ssid;
    QString pass;
    QString ip = QStringLiteral("192.168.50.1");

    auto parseFile = [&](const QString &path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            return false;
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                continue;
            const qsizetype eq = line.indexOf(QLatin1Char('='));
            if (eq <= 0)
                continue;
            const QString key = line.left(eq).trimmed();
            QString val = line.mid(eq + 1).trimmed();
            if (val.size() >= 2
                && ((val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"')))
                    || (val.startsWith(QLatin1Char('\'')) && val.endsWith(QLatin1Char('\''))))) {
                val = val.mid(1, val.size() - 2);
            }
            if (key == QLatin1String("SSID"))
                ssid = val;
            else if (key == QLatin1String("PASSPHRASE"))
                pass = val;
            else if (key == QLatin1String("IP") && !val.isEmpty())
                ip = val;
        }
        return !ssid.isEmpty();
    };

    if (!parseFile(QStringLiteral("/run/ralliart/wifi-ap.env")))
        parseFile(AppSettings::dataDir() + QStringLiteral("/wifi-ap.conf"));

    if (ssid != m_wifiApSsid || pass != m_wifiApPassphrase || ip != m_wifiApIp) {
        m_wifiApSsid = ssid;
        m_wifiApPassphrase = pass;
        m_wifiApIp = ip;
        emit wifiApChanged();
    }
}

void SystemControl::simulateIgnition(bool on)
{
    if (!m_simulated)
        return;
    setIgnition(on);
}

void SystemControl::simulateReverse(bool on)
{
    if (!m_simulated)
        return;
    setReverse(on);
}

void SystemControl::simulateLights(bool on)
{
    if (!m_simulated)
        return;
    setLights(on);
}
