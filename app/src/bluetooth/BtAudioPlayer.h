#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QStringList>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

// Spielt den A2DP-Musikstrom eines Handys ab: bluez-alsa-PCM -> Equalizer -> Ausgabe.
// (Ersetzt bluealsa-aplay für Musik, damit der Equalizer greift.)
class BtAudioPlayer : public QObject
{
    Q_OBJECT
public:
    explicit BtAudioPlayer(QObject *parent = nullptr);
    ~BtAudioPlayer() override;

    void setStream(const QString &address, bool active);

    // Lautstärke des Radios (0..100) ans Handy weitergeben (AVRCP), damit der
    // Regler am Handy mitläuft.
    void setCarVolume(int percent);

signals:
    // Lautstärketasten am Handy -> Lautstärke des Radios (0..100)
    void phoneVolumeChanged(int percent);

private slots:
    // org.bluealsa.PCM1 "Volume" (Lautstärketasten am Handy)
    void onPcmPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void start(const QString &address);
    void stop();
    void pollBus();
    void scheduleRetry(const QString &address);
    void watchPcm(const QString &address);
    void unwatchPcm();
    void sendLevel(int level);
    void teardownWorker();

    QString m_address;
    void *m_pipeline = nullptr; // GstElement*
    QTimer m_busTimer;
    int m_retries = 0;
    QString m_pcmPath;
    int m_carVolume = -1;   // 0..100
    int m_lastLevel = -1;   // zuletzt gesendeter/empfangener AVRCP-Wert (0..127), gegen Echo
    bool m_active = false;

    std::mutex m_teardownMutex;
    std::condition_variable m_teardownCv;
    std::deque<void *> m_teardownQueue; // GstElement*
    bool m_teardownQuit = false;
    std::thread m_teardownThread;
};
