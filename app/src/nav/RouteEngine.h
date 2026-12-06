#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <atomic>
#include <memory>

// Berechnet Routen in einem eigenen Thread. Ergebnis im OSRM-Format
// (Valhalla "format":"osrm" mit Spuren, Banner- und Sprachanweisungen).
// Ohne Valhalla (Desktop) entsteht eine einfache Demo-Route.
class RouteEngine : public QObject
{
    Q_OBJECT
public:
    explicit RouteEngine(QObject *parent = nullptr);
    ~RouteEngine() override;

    // Ort der Routing-Daten (valhalla.json + valhalla_tiles.tar)
    static QString mapsDir();
    static bool available();

    void cancel() { m_cancelled.store(true, std::memory_order_relaxed); }

public slots:
    void request(int id, double fromLat, double fromLon, double heading, double toLat, double toLon);

signals:
    void finished(int id, const QByteArray &osrmJson, const QString &error);

private:
#ifndef RHU_HAVE_VALHALLA
    QByteArray demoRoute(double fromLat, double fromLon, double toLat, double toLon) const;
#endif
    struct Impl;
    std::unique_ptr<Impl> d;
    std::atomic<bool> m_cancelled{false};
};

// Polyline mit 6 Nachkommastellen (Valhalla/OSRM) kodieren/dekodieren
namespace polyline6 {
struct Point { double lat; double lon; };
QList<Point> decode(const QByteArray &encoded);
QByteArray encode(const QList<Point> &points);
}
