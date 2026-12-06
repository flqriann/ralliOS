#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>

class QSocketNotifier;
class QTimer;

// USB-GPS (u-blox 7, z. B. VK-162) als /dev/ttyACM0. Liest NMEA direkt
// (RMC: Position/Geschwindigkeit/Kurs/Zeit, GGA: Fix-Qualität/Satelliten).
// Ab- und Anstecken wird erkannt; es wird alle 2 s neu versucht.
class GpsReceiver : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool present READ present NOTIFY statusChanged)       // Empfänger angesteckt
    Q_PROPERTY(bool fix READ fix NOTIFY statusChanged)               // gültige Position
    Q_PROPERTY(int satellites READ satellites NOTIFY statusChanged)        // für die Position genutzt
    Q_PROPERTY(int satellitesInView READ satellitesInView NOTIFY statusChanged)
    Q_PROPERTY(int bestSignal READ bestSignal NOTIFY statusChanged)     // dB-Hz, bester Satellit (0 = keiner)
    Q_PROPERTY(double latitude READ latitude NOTIFY positionChanged)
    Q_PROPERTY(double longitude READ longitude NOTIFY positionChanged)
    Q_PROPERTY(double speedKmh READ speedKmh NOTIFY positionChanged)
    Q_PROPERTY(double heading READ heading NOTIFY positionChanged)    // Grad, 0 = Nord
    Q_PROPERTY(bool simulated READ simulated NOTIFY statusChanged)

public:
    explicit GpsReceiver(QObject *parent = nullptr);
    ~GpsReceiver() override;

    bool present() const { return m_fd >= 0 || m_simulated; }
    bool fix() const { return m_fix; }
    int satellites() const { return m_satellites; }
    int satellitesInView() const { return m_inView; }
    int bestSignal() const { return m_bestSnr; }
    double latitude() const { return m_lat; }
    double longitude() const { return m_lon; }
    double speedKmh() const { return m_speed; }
    double heading() const { return m_heading; }
    bool simulated() const { return m_simulated; }

    // Testfahrt ohne Empfänger (Desktop oder RHU_NAV_SIM=1)
    void setSimulatedFix(double lat, double lon, double speedKmh, double heading);
    void stopSimulation();

signals:
    void statusChanged();
    void positionChanged();
    // UTC-Zeit aus dem Satellitensignal (zum Stellen der Uhr ohne Internet)
    void timeReceived(const QDateTime &utc);

private:
    void tryOpen();
    void closeDevice();
    void readData();
    void parseLine(const QByteArray &line);
    void handleRmc(const QList<QByteArray> &f);
    void handleGga(const QList<QByteArray> &f);
    void handleGsv(const QList<QByteArray> &f);
    void logStatus();
    void setFix(bool fix);

    QString m_device;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QTimer *m_retry = nullptr;
    QTimer *m_watchdog = nullptr;   // keine Daten mehr -> Fix verloren
    QByteArray m_buffer;

    bool m_fix = false;
    bool m_simulated = false;
    QElapsedTimer m_timeSyncTimer;
    int m_satellites = 0;
    int m_inView = 0, m_bestSnr = 0;
    struct GsvState {
        int inView = 0;
        int bestSnr = 0;
        int pendingBest = 0;
    };
    QHash<QByteArray, GsvState> m_gsv;   // je Konstellation (GP/GL/GA/GB)
    QTimer *m_statusLog = nullptr;
    double m_lat = 0, m_lon = 0, m_speed = 0, m_heading = 0;
};
