#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>

class AppSettings;
class QProcess;

// Gesamtlautstärke über den ALSA-softvol-Regler "Master" und Wahl der
// Soundkarte (/etc/init.d/S31audio). Wirkt auf alle Quellen inkl. AA und BT.
class VolumeControl : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    // [{id, name}] – "auto" + alle Soundkarten aus /proc/asound/cards
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY outputsChanged)
    Q_PROPERTY(QString output READ output NOTIFY outputsChanged)          // gewählt: auto | Karten-ID
    Q_PROPERTY(QString activeCard READ activeCard NOTIFY outputsChanged)  // tatsächlich benutzt

public:
    VolumeControl(AppSettings *settings, QObject *parent = nullptr);
    ~VolumeControl() override;

    int volume() const { return m_volume; }
    void setVolume(int volume);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);
    QVariantList outputs() const { return m_outputs; }
    QString output() const { return m_output; }
    QString activeCard() const { return m_activeCard; }

    Q_INVOKABLE void step(int delta) { setVolume(m_volume + delta); }
    Q_INVOKABLE void setOutput(const QString &cardId);

signals:
    void volumeChanged();
    void mutedChanged();
    void outputsChanged();

private:
    bool openMixer();
    void closeMixer();
    void apply(bool allowReopen = true);
    void refresh();
    void runAudioApply();

    AppSettings *m_settings;
    int m_volume;
    bool m_muted = false;
    QVariantList m_outputs;
    QString m_output = QStringLiteral("auto");
    QString m_activeCard;
    QTimer m_refreshTimer;
    QProcess *m_applyProc = nullptr;
    bool m_applyPending = false;
    void *m_mixer = nullptr; // snd_mixer_t*
    void *m_elem = nullptr;  // snd_mixer_elem_t*
    QList<void *> m_switches; // Ausschalter der Karte (echtes Stumm; softvol geht nur bis -51 dB)
    long expectedRaw() const;
    long m_appliedRaw = -1;   // zuletzt geschriebener Wert von "Master"
};
