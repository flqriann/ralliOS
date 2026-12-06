#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QVariantList>

#include <atomic>

class AppSettings;
class GpsReceiver;
class QThread;
class QTimer;
class RouteEngine;
class Speech;

// Zielführung: Route anfordern, Position auf der Route verfolgen,
// nächstes Manöver/Spuren/Restzeit bereitstellen, Ansagen auslösen,
// bei Abweichung neu berechnen.
class Navigator : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)            // idle | routing | active | arrived | error
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)   // Routing-Daten vorhanden
    Q_PROPERTY(QString destinationName READ destinationName NOTIFY stateChanged)
    Q_PROPERTY(bool simulating READ simulating NOTIFY stateChanged)
    Q_PROPERTY(bool rerouting READ rerouting NOTIFY stateChanged)

    // nächstes Manöver
    Q_PROPERTY(QString maneuverIcon READ maneuverIcon NOTIFY progressChanged)
    Q_PROPERTY(bool maneuverMirror READ maneuverMirror NOTIFY progressChanged)
    Q_PROPERTY(QString maneuverText READ maneuverText NOTIFY progressChanged)      // Straße / Richtung
    Q_PROPERTY(QString maneuverDetail READ maneuverDetail NOTIFY progressChanged)  // z. B. "2. Ausfahrt"
    Q_PROPERTY(double maneuverDistance READ maneuverDistance NOTIFY progressChanged)
    Q_PROPERTY(QVariantList lanes READ lanes NOTIFY progressChanged)             // [{icon, mirror, active}]
    Q_PROPERTY(QString currentStreet READ currentStreet NOTIFY progressChanged)

    // Gesamtfortschritt
    Q_PROPERTY(double remainingDistance READ remainingDistance NOTIFY progressChanged)  // m
    Q_PROPERTY(double remainingTime READ remainingTime NOTIFY progressChanged)          // s
    Q_PROPERTY(QDateTime eta READ eta NOTIFY progressChanged)

    Q_PROPERTY(QVariantList routeShape READ routeShape NOTIFY routeChanged)   // [QPointF(lon, lat)]
    Q_PROPERTY(QPointF destination READ destination NOTIFY routeChanged)      // (lon, lat)

public:
    Navigator(GpsReceiver *gps, Speech *speech, AppSettings *settings, QObject *parent = nullptr);
    ~Navigator() override;

    QString state() const { return m_state; }
    QString error() const { return m_error; }
    bool available() const;
    QString destinationName() const { return m_destName; }
    bool simulating() const { return m_simTimer != nullptr && m_simulating; }
    bool rerouting() const { return m_rerouting; }

    QString maneuverIcon() const { return m_icon; }
    bool maneuverMirror() const { return m_mirror; }
    QString maneuverText() const { return m_text; }
    QString maneuverDetail() const { return m_detail; }
    double maneuverDistance() const { return m_maneuverDistance; }
    QVariantList lanes() const { return m_lanes; }
    QString currentStreet() const { return m_street; }
    double remainingDistance() const { return m_remainingDistance; }
    double remainingTime() const { return m_remainingTime; }
    QDateTime eta() const { return m_eta; }
    QVariantList routeShape() const { return m_shapeVariant; }
    QPointF destination() const { return QPointF(m_destLon, m_destLat); }

    Q_INVOKABLE void navigateTo(double lat, double lon, const QString &name);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void repeatAnnouncement();
    Q_INVOKABLE void setSimulating(bool on);   // Testfahrt entlang der Route

signals:
    void stateChanged();
    void availableChanged();
    void progressChanged();
    void routeChanged();
    void requestRoute(int id, double fromLat, double fromLon, double heading, double toLat, double toLon);

private:
    struct Voice { double before; QString text; bool spoken; };
    struct Step {
        double start = 0, end = 0, duration = 0;
        QString type, modifier, name, banner;
        int exit = 0;
        QVariantList lanes;
        QList<Voice> voices;
    };

    bool setState(const QString &state, const QString &error = QString());
    void clearRoute();
    void startRouting(bool reroute, bool forceNotify = false);
    void onRouteFinished(int id, const QByteArray &json, const QString &error);
    void onPosition();
    void updateProgress(double along);
    void simulateStep();
    QPointF pointAt(double along, double *heading) const;

    GpsReceiver *m_gps;
    Speech *m_speech;
    AppSettings *m_settings;
    QThread *m_thread;
    RouteEngine *m_engine;
    std::atomic<bool> m_shuttingDown{false};
    bool m_available = false;

    QString m_state = QStringLiteral("idle");
    QString m_error;
    QString m_destName;
    double m_destLat = 0, m_destLon = 0;
    int m_requestId = 0;
    bool m_rerouting = false;
    QElapsedTimer m_lastRequestTimer;

    // Route
    QList<QPointF> m_shape;          // (lat, lon)
    QList<double> m_cum;             // Distanz entlang der Route je Punkt
    QVariantList m_shapeVariant;     // für QML/Karte (lon, lat)
    QList<Step> m_steps;
    double m_total = 0;

    // Fortschritt
    int m_segment = 0;
    double m_along = 0;
    int m_offRouteCount = 0;
    int m_step = -1;
    QString m_icon, m_text, m_detail, m_street;
    bool m_mirror = false;
    double m_maneuverDistance = 0;
    QVariantList m_lanes;
    double m_remainingDistance = 0, m_remainingTime = 0;
    QDateTime m_eta;
    QString m_lastAnnouncement;

    // Testfahrt
    QTimer *m_simTimer = nullptr;
    bool m_simulating = false;
    double m_simAlong = 0;
    QTimer *m_arrivedTimer = nullptr;
};
