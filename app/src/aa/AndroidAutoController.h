#pragma once

#include <QObject>
#include <functional>
#include <memory>

#include "video/FrameSource.h"
#include "video/VideoFrameItem.h"

class AppSettings;

// Qt-Fassade für Android Auto. Die aasdk-Implementierung steckt hinter einem
// Pimpl (AndroidAutoController.cpp); ohne aasdk wird ein Platzhalter gebaut.
class AndroidAutoController : public QObject, public TouchSink
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString phoneName READ phoneName NOTIFY stateChanged)
    Q_PROPERTY(bool wireless READ wireless NOTIFY stateChanged)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(FrameSource *frames READ frames CONSTANT)
    Q_PROPERTY(bool mediaPlaying READ mediaPlaying NOTIFY mediaPlayingChanged)

public:
    enum State { Unavailable, Waiting, Connecting, Running };
    Q_ENUM(State)

    AndroidAutoController(AppSettings *settings, QObject *parent = nullptr);
    ~AndroidAutoController() override;

    State state() const { return m_state; }
    QString statusText() const { return m_statusText; }
    QString phoneName() const { return m_phoneName; }
    bool wireless() const { return m_wireless; }
    bool supported() const;
    FrameSource *frames() { return &m_frames; }
    bool mediaPlaying() const { return m_mediaPlaying; }

    // Sichtbarkeit der AA-Seite -> Video-Fokus für das Handy
    Q_INVOKABLE void setProjectionVisible(bool visible);
    Q_INVOKABLE void setNightMode(bool night);
    // Lenkradtasten / Hardwaretasten: home, back, playpause, next, previous, voice
    Q_INVOKABLE void sendKey(const QString &key);
    Q_INVOKABLE void disconnectPhone();
    // Handy, das kabelloses Android Auto gestartet hat (BlueZ-Pfad), leer = keins
    QString wirelessDevice() const;
    // Sitzung beenden und alle Geräte aus dem WLAN werfen (WLAN ist nur für AA)
    void disconnectWireless();
    // Telefonliste: darf das Handy (BlueZ-Pfad) Android Auto kabellos starten?
    void setWirelessFilter(std::function<bool(const QString &devicePath)> filter);

    void sendTouch(Action action, int actionIndex, const QList<TouchPoint> &points) override;

signals:
    void stateChanged();
    void mediaPlayingChanged();
    // Handy verbindet sich -> UI zeigt AA-Seite
    void projectionRequested();
    // Nutzer hat in AA "Zurück zum Fahrzeug" gewaehlt
    void exitRequested();

public:
    // Von der Implementierung (beliebiger Thread) aufgerufen
    void postState(State state, const QString &text, const QString &phone = QString(), bool wireless = false);
    void postMediaPlaying(bool playing);
    void postExitRequest();

private:
    class WirelessBootstrap *m_bootstrap = nullptr;
    struct Private;
    std::unique_ptr<Private> d;
    AppSettings *m_settings;
    FrameSource m_frames;
    State m_state = Unavailable;
    QString m_statusText;
    QString m_phoneName;
    QString m_wirelessDevice;
    bool m_wireless = false;
    bool m_mediaPlaying = false;
    std::function<bool(const QString &)> m_wirelessFilter;
};
