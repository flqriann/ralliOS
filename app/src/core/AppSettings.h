#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QTimer>

// Persistente Einstellungen. Jede Q_PROPERTY wird automatisch aus der
// INI-Datei geladen und bei Änderung gespeichert (siehe Konstruktor).
class AppSettings : public QObject
{
    Q_OBJECT
    // Anzeige
    Q_PROPERTY(int brightness MEMBER brightness NOTIFY changed)            // 5..100 (Tag)
    Q_PROPERTY(int nightBrightness MEMBER nightBrightness NOTIFY changed)  // 5..100 (Nacht)
    Q_PROPERTY(QString nightMode MEMBER nightMode NOTIFY changed)          // auto | day | night
    // Audio
    Q_PROPERTY(int volume MEMBER volume NOTIFY changed)                    // 0..100
    Q_PROPERTY(QString eqGains MEMBER eqGains NOTIFY changed)              // 10 Werte in dB, kommagetrennt
    Q_PROPERTY(QString eqPreset MEMBER eqPreset NOTIFY changed)
    // System
    Q_PROPERTY(int shutdownDelay MEMBER shutdownDelay NOTIFY changed)      // Sekunden nach Zündung aus
    // Android Auto
    Q_PROPERTY(QString aaResolution MEMBER aaResolution NOTIFY changed)    // 800x480 | 1280x720 | 1920x1080
    Q_PROPERTY(int aaDpi MEMBER aaDpi NOTIFY changed)
    Q_PROPERTY(bool aaWireless MEMBER aaWireless NOTIFY changed)
    Q_PROPERTY(bool rightHandDrive MEMBER rightHandDrive NOTIFY changed)
    Q_PROPERTY(bool autoStartAndroidAuto MEMBER autoStartAndroidAuto NOTIFY changed)
    // Rückfahrkamera
    Q_PROPERTY(QString cameraDevice MEMBER cameraDevice NOTIFY changed)
    Q_PROPERTY(bool cameraMirror MEMBER cameraMirror NOTIFY changed)
    Q_PROPERTY(QString cameraNorm MEMBER cameraNorm NOTIFY changed)        // auto | PAL | NTSC (USB-Grabber)
    Q_PROPERTY(bool cameraGuides MEMBER cameraGuides NOTIFY changed)
    // Navigation
    Q_PROPERTY(bool navVoice MEMBER navVoice NOTIFY changed)               // Ansagen an/aus
    Q_PROPERTY(QString homeName MEMBER homeName NOTIFY changed)            // leer = keine Heimadresse
    Q_PROPERTY(double homeLat MEMBER homeLat NOTIFY changed)
    Q_PROPERTY(double homeLon MEMBER homeLon NOTIFY changed)
    Q_PROPERTY(QString navRecent MEMBER navRecent NOTIFY changed)          // JSON: [{name, detail, lat, lon}]
    // Telefon
    Q_PROPERTY(bool callAudioOnPhone MEMBER callAudioOnPhone NOTIFY changed) // Gesprächston am Handy (kein Mikro am Pi)

public:
    explicit AppSettings(QObject *parent = nullptr);
    ~AppSettings() override;

    static QString dataDir();

    int brightness = 80;
    int nightBrightness = 30;
    QString nightMode = QStringLiteral("auto");
    int volume = 60;
    QString eqGains = QStringLiteral("0,0,0,0,0,0,0,0,0,0");
    QString eqPreset = QStringLiteral("Flat");
    int shutdownDelay = 20;
    QString aaResolution = QStringLiteral("1280x720");
    int aaDpi = 140;
    bool aaWireless = true;
    bool rightHandDrive = false;
    bool autoStartAndroidAuto = true;
    QString cameraDevice = QStringLiteral("/dev/video0");
    bool cameraMirror = false;
    QString cameraNorm = QStringLiteral("auto");
    bool cameraGuides = true;
    bool navVoice = true;
    QString homeName;
    double homeLat = 0;
    double homeLon = 0;
    QString navRecent = QStringLiteral("[]");
    bool callAudioOnPhone = true;

signals:
    void changed();

private slots:
    void save();

private:
    QSettings m_store;
    QTimer m_saveTimer;
    bool m_loading = false;
};
