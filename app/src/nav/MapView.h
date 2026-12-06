#pragma once

#include <QPointF>
#include <QVariantList>

class QPainter;
#include <QtQml/qqmlregistration.h>

#include <QQuickItem>

// Kartenansicht. Auf dem Fahrzeug: MapLibre (Vektorkarte, OpenGL ES) mit
// Offline-Daten aus <maps>/style.json + tiles.mbtiles. Am Desktop: einfache
// Ersatzdarstellung (Raster + Route), damit die Oberfläche testbar bleibt.
//
// Die Fahrzeugposition zeichnet QML (Pfeil) am Punkt "focus": dort liegt
// die Kartenmitte (latitude/longitude). focusRatio verschiebt ihn nach unten,
// damit beim Fahren mehr Strecke voraus sichtbar ist.
//
// MapView ist ein normales QQuickItem (damit qmllint den Typ auflösen kann);
// gezeichnet wird von einem Kind-Element: MapLibre-Framebuffer auf dem Pi,
// QPainter-Ersatz am Desktop (siehe MapView.cpp).
class MapView : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(double latitude READ latitude WRITE setLatitude NOTIFY cameraChanged)
    Q_PROPERTY(double longitude READ longitude WRITE setLongitude NOTIFY cameraChanged)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY cameraChanged)
    Q_PROPERTY(double bearing READ bearing WRITE setBearing NOTIFY cameraChanged)
    Q_PROPERTY(double pitch READ pitch WRITE setPitch NOTIFY cameraChanged)
    Q_PROPERTY(double focusRatio READ focusRatio WRITE setFocusRatio NOTIFY cameraChanged)   // 0.5 = Mitte
    Q_PROPERTY(QPointF focusPoint READ focusPoint NOTIFY cameraChanged)
    Q_PROPERTY(QVariantList route READ route WRITE setRoute NOTIFY routeChanged)   // [QPointF(lon, lat)]
    Q_PROPERTY(QPointF destination READ destination WRITE setDestination NOTIFY routeChanged)   // (lon, lat), (0,0) = keins
    Q_PROPERTY(bool available READ available CONSTANT)   // Offline-Karte vorhanden

public:
    explicit MapView(QQuickItem *parent = nullptr);

    double latitude() const { return m_lat; }
    double longitude() const { return m_lon; }
    double zoom() const { return m_zoom; }
    double bearing() const { return m_bearing; }
    double pitch() const { return m_pitch; }
    double focusRatio() const { return m_focusRatio; }
    QPointF focusPoint() const { return QPointF(width() / 2, height() * m_focusRatio); }
    QVariantList route() const { return m_route; }
    QPointF destination() const { return m_destination; }
    bool available() const;

    void setLatitude(double v);
    void setLongitude(double v);
    void setZoom(double v);
    void setBearing(double v);
    void setPitch(double v);
    void setFocusRatio(double v);
    void setRoute(const QVariantList &route);
    void setDestination(const QPointF &d);

    // Verschieben um Bildschirmpixel (Ziehen mit dem Finger)
    Q_INVOKABLE void panBy(double dx, double dy);
    // Ausschnitt so wählen, dass die ganze Route sichtbar ist
    Q_INVOKABLE void fitRoute(double padding = 60);
    // Bildschirmposition eines Punktes (nur ohne Neigung exakt)
    Q_INVOKABLE QPointF toScreen(double lat, double lon) const;

    static QString mapsDir();

    // für die Zeichenfläche
    int routeVersion() const { return m_routeVersion; }
    QByteArray routeGeoJson() const;
    void paintFallback(QPainter *painter, const QSizeF &size) const;

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

signals:
    void cameraChanged();
    void routeChanged();

private:
    void changed();
    double metersPerPixel() const;

    double m_lat = 48.30639, m_lon = 14.28611;   // Linz
    double m_zoom = 15, m_bearing = 0, m_pitch = 0;
    double m_focusRatio = 0.5;
    QVariantList m_route;
    QPointF m_destination;
    int m_routeVersion = 0;
    mutable QByteArray m_routeGeoJsonCache;
    mutable int m_routeGeoJsonVersion = -1;
    QQuickItem *m_surface = nullptr;
};
