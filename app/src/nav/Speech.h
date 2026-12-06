#pragma once

#include <QObject>
#include <QString>

class QProcess;
class QTimer;

// Navi-Ansagen mit Piper (Stimme Kerstin). Piper läuft dauerhaft und hält das
// Modell im Speicher, damit kurze Ansagen sofort kommen. Ausgabe über ALSA
// "default" (dmix mischt mit der Musik).
class Speech : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool speaking READ speaking NOTIFY speakingChanged)

public:
    explicit Speech(QObject *parent = nullptr);
    ~Speech() override;

    bool available() const { return m_available; }
    bool speaking() const { return m_speaking; }

public slots:
    void say(const QString &text);

signals:
    void speakingChanged();

private:
    void ensureRunning();
    void stopProcesses();
    bool isRunning() const;

    bool m_available = false;
    bool m_speaking = false;
    QProcess *m_piper = nullptr;
    QProcess *m_aplay = nullptr;
    QTimer *m_done = nullptr;
    QTimer *m_readyRetry = nullptr;
    int m_readyAttempts = 0;
};
