#pragma once

#include <QDateTime>
#include <QObject>
#include <QTimer>

class AppSettings;
class GpioInputs;

// Fahrzeug- und Systemzustand: Zündung/Abschaltung, Rückwärtsgang,
// Tag/Nacht, Displayhelligkeit, Verstärker-Remote, CPU-Temperatur.
class SystemControl : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ignition READ ignition NOTIFY ignitionChanged)
    Q_PROPERTY(bool reverse READ reverse NOTIFY reverseChanged)
    Q_PROPERTY(bool lights READ lights NOTIFY lightsChanged)
    Q_PROPERTY(bool night READ night NOTIFY nightChanged)
    Q_PROPERTY(bool shutdownPending READ shutdownPending NOTIFY shutdownChanged)
    Q_PROPERTY(int shutdownCountdown READ shutdownCountdown NOTIFY shutdownChanged)
    Q_PROPERTY(bool poweringOff READ poweringOff NOTIFY poweringOffChanged)   // Abschiedsanimation läuft
    Q_PROPERTY(bool backlightAvailable READ backlightAvailable CONSTANT)
    Q_PROPERTY(double cpuTemperature READ cpuTemperature NOTIFY cpuTemperatureChanged)
    Q_PROPERTY(bool simulated READ simulated CONSTANT)
    // IPv4-Adresse am LAN (eth0) für SSH, leer ohne Kabel
    Q_PROPERTY(QString lanAddress READ lanAddress NOTIFY lanAddressChanged)
    // Eigenes Pi-WLAN (S60wifiap) für Wireless AA & SSH im Auto
    Q_PROPERTY(QString wifiApSsid READ wifiApSsid NOTIFY wifiApChanged)
    Q_PROPERTY(QString wifiApPassphrase READ wifiApPassphrase NOTIFY wifiApChanged)
    Q_PROPERTY(QString wifiApIp READ wifiApIp NOTIFY wifiApChanged)
    // false, solange die Uhr offensichtlich nicht gestellt ist (Jahr < 2024)
    Q_PROPERTY(bool clockValid READ clockValid NOTIFY clockChanged)
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    SystemControl(AppSettings *settings, QObject *parent = nullptr);

    bool ignition() const { return m_ignition; }
    bool reverse() const { return m_reverse; }
    bool lights() const { return m_lights; }
    bool night() const { return m_night; }
    bool shutdownPending() const { return m_shutdownTimer.isActive(); }
    int shutdownCountdown() const { return m_countdown; }
    bool poweringOff() const { return m_poweringOff; }
    bool backlightAvailable() const { return !m_backlightPath.isEmpty(); }
    double cpuTemperature() const { return m_cpuTemp; }
    bool simulated() const { return m_simulated; }
    QString lanAddress() const { return m_lanAddress; }
    QString wifiApSsid() const { return m_wifiApSsid; }
    QString wifiApPassphrase() const { return m_wifiApPassphrase; }
    QString wifiApIp() const { return m_wifiApIp; }
    bool clockValid() const;
    QString version() const { return QStringLiteral(RHU_VERSION); }

    Q_INVOKABLE void powerOff();
    Q_INVOKABLE void reboot();
    Q_INVOKABLE void cancelShutdown();
    Q_INVOKABLE void setAmplifier(bool on);
    // Uhr von Hand stellen: um delta Sekunden verschieben (z. B. ±3600 für Stunden)
    Q_INVOKABLE void adjustClock(int deltaSeconds);
    // Uhr aus dem GPS-Signal stellen (nur bei Abweichung > 2 s)
    void setClockFromGps(const QDateTime &utc);

    // Für Desktop-Tests (Tastatur in Main.qml)
    Q_INVOKABLE void simulateIgnition(bool on);
    Q_INVOKABLE void simulateReverse(bool on);
    Q_INVOKABLE void simulateLights(bool on);

signals:
    void ignitionChanged();
    void reverseChanged();
    void lightsChanged();
    void nightChanged();
    void shutdownChanged();
    void cpuTemperatureChanged();
    void lanAddressChanged();
    void wifiApChanged();
    void clockChanged();
    void aboutToPowerOff();
    void poweringOffChanged();

private:
    void setIgnition(bool on);
    void setReverse(bool on);
    void setLights(bool on);
    void updateNight();
    void applyBrightness();
    void tickShutdown();
    void readCpuTemperature();
    void readLanAddress();
    void readWifiApInfo();
    void saveClock();
    void writeRtc();
    void finalPowerAction(const QString &command);
    void executePowerAction(const QString &command);

    AppSettings *m_settings;
    GpioInputs *m_gpio;
    bool m_simulated = false;
    bool m_ignition = true;
    bool m_ignitionSeen = false;
    bool m_reverse = false;
    bool m_lights = false;
    bool m_night = false;
    int m_countdown = 0;
    bool m_poweringOff = false;
    double m_cpuTemp = 0.0;
    QString m_backlightPath;
    QString m_lanAddress;
    QString m_wifiApSsid;
    QString m_wifiApPassphrase;
    QString m_wifiApIp = QStringLiteral("192.168.50.1");
    int m_backlightMax = 255;
    qint64 m_lastBacklightRaw = -1;
    QTimer m_shutdownTimer;
    QTimer m_tempTimer;
    QTimer m_clockTimer;
    QTimer *m_ampTimer = nullptr;
    int m_ampTicks = 0;
    int m_clockBootTicks = 0;
    int m_clockMinutes = 0;
    bool m_clockValid = false;
    bool m_hwclockBusy = false;
};
