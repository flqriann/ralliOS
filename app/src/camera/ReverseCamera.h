#pragma once

#include <QObject>
#include <QTimer>

#include "video/FrameSource.h"

class AppSettings;

// USB-/UVC-Rückfahrkamera über GStreamer (v4l2src -> appsink).
// Läuft nur, solange der Rückwärtsgang eingelegt ist (oder Vorschau).
class ReverseCamera : public QObject
{
    Q_OBJECT
    Q_PROPERTY(FrameSource *frames READ frames CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString error READ error NOTIFY runningChanged)

public:
    ReverseCamera(AppSettings *settings, QObject *parent = nullptr);
    ~ReverseCamera() override;

    FrameSource *frames() { return &m_frames; }
    bool running() const { return m_pipeline != nullptr || m_testTimer.isActive(); }
    QString error() const { return m_error; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();

signals:
    void runningChanged();

private:
    void pushTestFrame();
    void pollBus();

private:
    AppSettings *m_settings;
    FrameSource m_frames;
    QString m_error;
    void *m_pipeline = nullptr; // GstElement*
    QTimer m_busTimer;          // GstBus auf Fehler/EOS prüfen
    QTimer m_testTimer;         // Testbild ohne GStreamer
    int m_testFrame = 0;
};
