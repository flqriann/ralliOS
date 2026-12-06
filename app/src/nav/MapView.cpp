#include "MapView.h"

#include "RouteEngine.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QtMath>

#include <cmath>
#include <memory>

#include <QPainter>
#include <QPainterPath>

#ifdef RHU_HAVE_MAPLIBRE
#include <QMapLibre/Map>
#include <QMapLibre/Settings>
#include <QMargins>
#include <QOpenGLFramebufferObject>
#include <QQuickFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#else
#include <QQuickPaintedItem>
#endif

namespace {
constexpr double kTile = 512.0;          // MapLibre: 512-px-Kacheln
constexpr double kEarthCirc = 40075016.686;
constexpr double kMaxLat = 85.0511;

double clampLat(double lat)
{
    return qBound(-kMaxLat, lat, kMaxLat);
}

double wrapLon(double lon)
{
    if (lon >= -180.0 && lon <= 180.0)
        return lon;
    lon = std::fmod(lon + 180.0, 360.0);
    if (lon < 0.0)
        lon += 360.0;
    return lon - 180.0;
}

// Web-Mercator: Weltpixel bei Zoom z
QPointF project(double lat, double lon, double z)
{
    const double scale = kTile * std::pow(2.0, z);
    const double x = (lon + 180.0) / 360.0 * scale;
    const double s = qSin(qDegreesToRadians(clampLat(lat)));
    const double y = (0.5 - std::log((1 + s) / (1 - s)) / (4 * M_PI)) * scale;
    return QPointF(x, y);
}

QPointF unproject(const QPointF &p, double z)
{
    const double scale = kTile * std::pow(2.0, z);
    const double lon = p.x() / scale * 360.0 - 180.0;
    const double n = M_PI - 2.0 * M_PI * p.y() / scale;
    const double lat = qRadiansToDegrees(std::atan(std::sinh(n)));
    return QPointF(lat, lon);
}
} // namespace

// Zeichenfläche (unten in dieser Datei, je nach Plattform)
static QQuickItem *createSurface(MapView *view);

MapView::MapView(QQuickItem *parent)
    : QQuickItem(parent)
{
    // Fokuspunkt hängt von der Größe ab
    connect(this, &QQuickItem::widthChanged, this, &MapView::cameraChanged);
    connect(this, &QQuickItem::heightChanged, this, &MapView::cameraChanged);
    m_surface = createSurface(this);
}

void MapView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    m_surface->setSize(newGeometry.size());
}

QString MapView::mapsDir()
{
    return RouteEngine::mapsDir();
}

bool MapView::available() const
{
#ifdef RHU_HAVE_MAPLIBRE
    return QFileInfo::exists(mapsDir() + QStringLiteral("/style.json"));
#else
    return true;
#endif
}

void MapView::changed()
{
    emit cameraChanged();
    m_surface->update();
}

void MapView::setLatitude(double v)
{
    if (!std::isfinite(v))
        return;
    v = clampLat(v);
    if (!qFuzzyCompare(m_lat + 1.0, v + 1.0)) {
        m_lat = v;
        changed();
    }
}

void MapView::setLongitude(double v)
{
    if (!std::isfinite(v))
        return;
    v = wrapLon(v);
    if (!qFuzzyCompare(m_lon + 1.0, v + 1.0)) {
        m_lon = v;
        changed();
    }
}

void MapView::setZoom(double v)
{
    if (!std::isfinite(v))
        return;
    v = qBound(3.0, v, 19.0);
    if (!qFuzzyCompare(m_zoom, v)) {
        m_zoom = v;
        changed();
    }
}

void MapView::setBearing(double v)
{
    if (!std::isfinite(v))
        return;
    v = std::fmod(std::fmod(v, 360.0) + 360.0, 360.0);
    if (!qFuzzyCompare(m_bearing + 1.0, v + 1.0)) {
        m_bearing = v;
        changed();
    }
}

void MapView::setPitch(double v)
{
    if (!std::isfinite(v))
        return;
    v = qBound(0.0, v, 60.0);
    if (!qFuzzyCompare(m_pitch + 1.0, v + 1.0)) {
        m_pitch = v;
        changed();
    }
}

void MapView::setFocusRatio(double v)
{
    if (!std::isfinite(v))
        return;
    v = qBound(0.2, v, 0.85);
    if (!qFuzzyCompare(m_focusRatio, v)) {
        m_focusRatio = v;
        changed();
    }
}

void MapView::setRoute(const QVariantList &route)
{
    m_route = route;
    ++m_routeVersion;
    emit routeChanged();
    m_surface->update();
}

void MapView::setDestination(const QPointF &d)
{
    if (m_destination == d)
        return;
    m_destination = d;
    ++m_routeVersion;
    emit routeChanged();
    m_surface->update();
}

double MapView::metersPerPixel() const
{
    return kEarthCirc * qCos(qDegreesToRadians(m_lat)) / (kTile * std::pow(2.0, m_zoom));
}

void MapView::panBy(double dx, double dy)
{
    if (!std::isfinite(dx) || !std::isfinite(dy))
        return;
    // Bildschirm -> Karte: Drehung um die Fahrtrichtung rückgängig machen
    const double r = qDegreesToRadians(m_bearing);
    const double mx = dx * qCos(r) - dy * qSin(r);
    const double my = dx * qSin(r) + dy * qCos(r);
    const QPointF c = project(m_lat, m_lon, m_zoom) - QPointF(mx, my);
    const QPointF ll = unproject(c, m_zoom);
    m_lat = clampLat(ll.x());
    m_lon = wrapLon(ll.y());
    changed();
}

void MapView::fitRoute(double padding)
{
    if (m_route.size() < 2 || width() <= 2 * padding || height() <= 2 * padding)
        return;
    double minLat = 90, maxLat = -90, minLon = 180, maxLon = -180;
    for (const QVariant &v : m_route) {
        const QPointF p = v.toPointF();
        minLon = qMin(minLon, p.x());
        maxLon = qMax(maxLon, p.x());
        minLat = qMin(minLat, p.y());
        maxLat = qMax(maxLat, p.y());
    }
    const QPointF a = project(maxLat, minLon, 0), b = project(minLat, maxLon, 0);
    const double w = qMax(1e-9, b.x() - a.x()), h = qMax(1e-9, b.y() - a.y());
    const double z = std::log2(qMin((width() - 2 * padding) / w, (height() - 2 * padding) / h));
    m_bearing = 0;
    m_pitch = 0;
    m_focusRatio = 0.5;
    m_zoom = qBound(3.0, z, 17.0);
    const QPointF c = unproject((a + b) / 2, 0);
    m_lat = clampLat(c.x());
    m_lon = wrapLon(c.y());
    changed();
}

QPointF MapView::toScreen(double lat, double lon) const
{
    const QPointF d = project(lat, lon, m_zoom) - project(m_lat, m_lon, m_zoom);
    const double r = -qDegreesToRadians(m_bearing);
    return focusPoint() + QPointF(d.x() * qCos(r) - d.y() * qSin(r), d.x() * qSin(r) + d.y() * qCos(r));
}

QByteArray MapView::routeGeoJson() const
{
    if (m_routeGeoJsonVersion == m_routeVersion)
        return m_routeGeoJsonCache;
    QJsonArray coords;
    for (const QVariant &v : m_route) {
        const QPointF p = v.toPointF();
        coords.append(QJsonArray {p.x(), p.y()});
    }
    QJsonArray features;
    if (coords.size() >= 2)
        features.append(QJsonObject {
            {"type", "Feature"}, {"properties", QJsonObject {{"kind", "route"}}},
            {"geometry", QJsonObject {{"type", "LineString"}, {"coordinates", coords}}}});
    if (!m_destination.isNull())
        features.append(QJsonObject {
            {"type", "Feature"}, {"properties", QJsonObject {{"kind", "destination"}}},
            {"geometry", QJsonObject {{"type", "Point"}, {"coordinates", QJsonArray {m_destination.x(), m_destination.y()}}}}});
    m_routeGeoJsonCache = QJsonDocument(QJsonObject {{"type", "FeatureCollection"}, {"features", features}}).toJson(QJsonDocument::Compact);
    m_routeGeoJsonVersion = m_routeVersion;
    return m_routeGeoJsonCache;
}

// =====================================================================================
#ifdef RHU_HAVE_MAPLIBRE

namespace {
class MapRenderer : public QQuickFramebufferObject::Renderer
{
public:
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override
    {
        QOpenGLFramebufferObjectFormat format;
        format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        return new QOpenGLFramebufferObject(size, format);
    }

    void synchronize(QQuickFramebufferObject *item) override
    {
        auto *view = static_cast<MapView *>(item->parentItem());
        if (!view)
            return;
        m_dpr = item->window() ? item->window()->effectiveDevicePixelRatio() : 1.0;
        m_size = QSize(qRound(item->width()), qRound(item->height()));
        if (m_size.isEmpty())
            return;

        if (!m_map) {
            QMapLibre::Settings settings;
            settings.setContextMode(QMapLibre::Settings::SharedGLContext);
            settings.setCacheDatabasePath(QStringLiteral(":memory:"));
            settings.setCacheDatabaseMaximumSize(8 * 1024 * 1024);
            settings.setDefaultCoordinate(QMapLibre::Coordinate(view->latitude(), view->longitude()));
            settings.setDefaultZoom(view->zoom());
            m_map = std::make_unique<QMapLibre::Map>(nullptr, settings, m_size, m_dpr);
            m_renderedSize = m_size;
            QObject::connect(m_map.get(), &QMapLibre::Map::needsRendering,
                             item, &QQuickItem::update, Qt::QueuedConnection);
            QObject::connect(m_map.get(), &QMapLibre::Map::mapChanged, m_map.get(),
                             [this](QMapLibre::Map::MapChange change) {
                if (change == QMapLibre::Map::MapChangeDidFinishLoadingStyle) {
                    m_styleLoaded = true;
                    m_routeVersion = -1;   // Route neu setzen
                }
            });
            QObject::connect(m_map.get(), &QMapLibre::Map::mapChanged, item,
                             [item](QMapLibre::Map::MapChange change) {
                if (change == QMapLibre::Map::MapChangeDidFinishLoadingStyle)
                    item->update();
            }, Qt::QueuedConnection);
            m_map->setStyleUrl(QUrl::fromLocalFile(MapView::mapsDir() + QStringLiteral("/style.json")).toString());
        }

        // Kamera: Fokuspunkt über den oberen oder unteren Rand verschieben
        const double delta = (2.0 * view->focusRatio() - 1.0) * view->height();
        const int top = delta > 0.0 ? qRound(delta) : 0;
        const int bottom = delta < 0.0 ? qRound(-delta) : 0;
        const QMargins margins(0, top, 0, bottom);
        if (!m_cameraInit || m_margins != margins) {
            m_map->setMargins(margins);
            m_margins = margins;
        }
        const double lat = view->latitude();
        const double lon = view->longitude();
        const double zoom = view->zoom();
        if (!m_cameraInit || m_lat != lat || m_lon != lon || m_zoom != zoom) {
            m_map->setCoordinateZoom(QMapLibre::Coordinate(lat, lon), zoom);
            m_lat = lat;
            m_lon = lon;
            m_zoom = zoom;
        }
        const double bearing = view->bearing();
        if (!m_cameraInit || m_bearing != bearing) {
            m_map->setBearing(bearing);
            m_bearing = bearing;
        }
        const double pitch = view->pitch();
        if (!m_cameraInit || m_pitch != pitch) {
            m_map->setPitch(pitch);
            m_pitch = pitch;
        }
        m_cameraInit = true;

        if (m_styleLoaded && m_routeVersion != view->routeVersion()) {
            m_routeVersion = view->routeVersion();
            m_map->updateSource(QStringLiteral("route"), QVariantMap {{QStringLiteral("data"), view->routeGeoJson()}});
        }
    }

    void render() override
    {
        QOpenGLFramebufferObject *fbo = framebufferObject();
        if (!m_map || !fbo || m_size.isEmpty())
            return;
        if (m_renderedSize != m_size) {
            m_map->resize(m_size);
            m_renderedSize = m_size;
        }
        m_map->setOpenGLFramebufferObject(fbo->handle(), fbo->size());
        m_map->render();
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    QSize m_size;
    QSize m_renderedSize;
    qreal m_dpr = 1;
    bool m_styleLoaded = false;
    bool m_cameraInit = false;
    QMargins m_margins;
    double m_lat = 0, m_lon = 0, m_zoom = 0, m_bearing = 0, m_pitch = 0;
    int m_routeVersion = -1;
    std::unique_ptr<QMapLibre::Map> m_map;   // zuletzt deklarieren -> zuerst zerstört
};

class MapSurface : public QQuickFramebufferObject
{
public:
    explicit MapSurface(QQuickItem *parent) : QQuickFramebufferObject(parent)
    {
        setMirrorVertically(qgetenv("RHU_MAP_FLIP") != "0");   // FBO-Bild steht sonst Kopf
    }
    Renderer *createRenderer() const override { return new MapRenderer; }
};
} // namespace

static QQuickItem *createSurface(MapView *view)
{
    return new MapSurface(view);
}

#else   // Desktop-Ersatz

namespace {
class FallbackSurface : public QQuickPaintedItem
{
public:
    explicit FallbackSurface(MapView *view) : QQuickPaintedItem(view), m_view(view)
    {
        setAntialiasing(true);
        setOpaquePainting(true);
    }
    void paint(QPainter *p) override { m_view->paintFallback(p, size()); }
private:
    MapView *m_view;
};
} // namespace

static QQuickItem *createSurface(MapView *view)
{
    return new FallbackSurface(view);
}

#endif

// =====================================================================================
// Ersatzdarstellung (Desktop): Raster als Straßenersatz, Route, Ziel

void MapView::paintFallback(QPainter *p, const QSizeF &size) const
{
    p->fillRect(QRectF(QPointF(), size), QColor(0x0b, 0x0d, 0x0e));
    p->setRenderHint(QPainter::Antialiasing);

    p->save();
    p->translate(focusPoint());
    p->rotate(-m_bearing);
    const QPointF center = project(m_lat, m_lon, m_zoom);

    // Raster alle 100 m als Straßenersatz
    const double mpp = metersPerPixel();
    const double stepPx = 100.0 / mpp;
    const double extent = std::hypot(width(), height());
    if (stepPx > 6) {
        p->setPen(QPen(QColor(0x17, 0x1a, 0x1c), qMax(1.0, 6.0 / mpp)));
        const double ox = std::fmod(center.x(), stepPx), oy = std::fmod(center.y(), stepPx);
        for (double x = -extent - ox; x < extent; x += stepPx)
            p->drawLine(QPointF(x, -extent), QPointF(x, extent));
        for (double y = -extent - oy; y < extent; y += stepPx)
            p->drawLine(QPointF(-extent, y), QPointF(extent, y));
    }

    if (m_route.size() >= 2) {
        QPainterPath path;
        for (int i = 0; i < m_route.size(); ++i) {
            const QPointF ll = m_route[i].toPointF();
            const QPointF s = project(ll.y(), ll.x(), m_zoom) - center;
            i == 0 ? path.moveTo(s) : path.lineTo(s);
        }
        p->setPen(QPen(QColor(0x0f, 0x4a, 0x5c), 13, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
        p->setPen(QPen(QColor(0x65, 0xdb, 0xff), 8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
    }
    if (!m_destination.isNull()) {
        const QPointF s = project(m_destination.y(), m_destination.x(), m_zoom) - center;
        p->setPen(QPen(Qt::white, 3));
        p->setBrush(QColor(0xe5, 0x18, 0x19));
        p->drawEllipse(s, 9, 9);
    }
    p->restore();
}
