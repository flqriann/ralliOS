#include "RouteEngine.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#ifdef RHU_HAVE_VALHALLA
#include <QFileInfo>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <valhalla/tyr/actor.h>
#else
#include <QtMath>
#endif

// ---- Polyline6 -------------------------------------------------------------------

QList<polyline6::Point> polyline6::decode(const QByteArray &encoded)
{
    QList<Point> points;
    qint64 lat = 0, lon = 0;
    int i = 0;
    const int n = encoded.size();
    auto next = [&](qint64 &value) {
        quint64 result = 0;
        int shift = 0;
        int b;
        do {
            if (i >= n || shift >= 60)
                return false;
            b = int(static_cast<unsigned char>(encoded.at(i++))) - 63;
            if (b < 0)
                return false;
            result |= quint64(b & 0x1f) << shift;
            shift += 5;
        } while (b >= 0x20);
        value += static_cast<qint64>((result & 1) ? ~(result >> 1) : (result >> 1));
        return true;
    };
    while (i < n) {
        if (!next(lat) || !next(lon))
            break;
        points.append({lat / 1e6, lon / 1e6});
    }
    return points;
}

QByteArray polyline6::encode(const QList<Point> &points)
{
    QByteArray out;
    qint64 pLat = 0, pLon = 0;
    auto put = [&out](qint64 v) {
        quint64 u = static_cast<quint64>(v) << 1;
        if (v < 0)
            u = ~u;
        while (u >= 0x20) {
            out.append(char((0x20 | (u & 0x1f)) + 63));
            u >>= 5;
        }
        out.append(char(u + 63));
    };
    for (const Point &p : points) {
        const qint64 lat = qRound64(p.lat * 1e6), lon = qRound64(p.lon * 1e6);
        put(lat - pLat);
        put(lon - pLon);
        pLat = lat;
        pLon = lon;
    }
    return out;
}

// ---- Engine ------------------------------------------------------------------------

struct RouteEngine::Impl
{
#ifdef RHU_HAVE_VALHALLA
    std::unique_ptr<valhalla::tyr::actor_t> actor;
#endif
};

RouteEngine::RouteEngine(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<Impl>())
{
}

RouteEngine::~RouteEngine() = default;

QString RouteEngine::mapsDir()
{
    if (qEnvironmentVariableIsSet("RHU_MAPS_DIR"))
        return qEnvironmentVariable("RHU_MAPS_DIR");
    return QStringLiteral("/data/maps");
}

bool RouteEngine::available()
{
#ifdef RHU_HAVE_VALHALLA
    return QFileInfo::exists(mapsDir() + QStringLiteral("/valhalla.json"));
#else
    return true;   // Demo-Route
#endif
}

void RouteEngine::request(int id, double fromLat, double fromLon, double heading, double toLat, double toLon)
{
    if (m_cancelled.load(std::memory_order_relaxed))
        return;
#ifdef RHU_HAVE_VALHALLA
    try {
        if (!d->actor) {
            boost::property_tree::ptree config;
            boost::property_tree::read_json((mapsDir() + QStringLiteral("/valhalla.json")).toStdString(), config);
            d->actor = std::make_unique<valhalla::tyr::actor_t>(config, true);
        }
        QJsonObject from {{"lat", fromLat}, {"lon", fromLon}, {"type", "break"}};
        if (heading >= 0) {
            from.insert("heading", heading);
            from.insert("heading_tolerance", 60);
        }
        const QJsonObject req {
            {"locations", QJsonArray {from, QJsonObject {{"lat", toLat}, {"lon", toLon}, {"type", "break"}}}},
            {"costing", "auto"},
            {"units", "kilometers"},
            {"language", "de-DE"},
            {"format", "osrm"},
            {"banner_instructions", true},
            {"voice_instructions", true},
            {"shape_format", "polyline6"},
        };
        const std::string result = d->actor->route(QJsonDocument(req).toJson(QJsonDocument::Compact).toStdString());
        emit finished(id, QByteArray::fromStdString(result), QString());
    } catch (const std::exception &e) {
        qWarning("Routing: %s", e.what());
        emit finished(id, QByteArray(), QString::fromUtf8(e.what()));
    }
#else
    Q_UNUSED(heading)
    emit finished(id, demoRoute(fromLat, fromLon, toLat, toLon), QString());
#endif
}

#ifndef RHU_HAVE_VALHALLA
// Demo: erst in Nord-Süd-, dann in Ost-West-Richtung, mit Spuren und Ansagen.
QByteArray RouteEngine::demoRoute(double fromLat, double fromLon, double toLat, double toLon) const
{
    const double mPerLat = 111320.0;
    const double mPerLon = 111320.0 * qCos(qDegreesToRadians(fromLat));
    const double leg1 = qAbs(toLat - fromLat) * mPerLat;
    const double leg2 = qAbs(toLon - fromLon) * mPerLon;
    const bool north = toLat > fromLat, east = toLon > fromLon;
    const QString turn = (north == east) ? QStringLiteral("right") : QStringLiteral("left");
    const QString turnDe = turn == QLatin1String("right") ? QStringLiteral("rechts") : QStringLiteral("links");

    QList<polyline6::Point> line;
    const int n1 = 20, n2 = 20;
    for (int i = 0; i <= n1; ++i)
        line.append({fromLat + (toLat - fromLat) * i / n1, fromLon});
    for (int i = 1; i <= n2; ++i)
        line.append({toLat, fromLon + (toLon - fromLon) * i / n2});

    auto lanes = [&](bool forTurn) {
        QJsonArray arr;
        arr.append(QJsonObject {{"indications", QJsonArray {"left"}}, {"valid", forTurn && turn == QLatin1String("left")}});
        arr.append(QJsonObject {{"indications", QJsonArray {"straight"}}, {"valid", !forTurn}});
        arr.append(QJsonObject {{"indications", QJsonArray {"straight", "right"}}, {"valid", !forTurn || turn == QLatin1String("right")}});
        return arr;
    };
    auto voice = [](double at, const QString &text) {
        return QJsonObject {{"distanceAlongGeometry", at}, {"announcement", text}};
    };

    const double speed = 50 / 3.6;
    QJsonArray steps;
    steps.append(QJsonObject {
        {"distance", leg1}, {"duration", leg1 / speed}, {"name", "Landstraße"},
        {"maneuver", QJsonObject {{"type", "depart"}, {"modifier", "straight"}, {"location", QJsonArray {fromLon, fromLat}}}},
        {"intersections", QJsonArray {QJsonObject {{"location", QJsonArray {fromLon, fromLat}}}}},
        {"voiceInstructions", QJsonArray {
            voice(leg1, QStringLiteral("Fahren Sie auf der Landstraße.")),
            voice(qMin(500.0, leg1), QStringLiteral("In 500 Metern %1 abbiegen auf Hauptstraße.").arg(turnDe)),
            voice(qMin(80.0, leg1), QStringLiteral("Jetzt %1 abbiegen.").arg(turnDe)),
        }},
    });
    steps.append(QJsonObject {
        {"distance", leg2}, {"duration", leg2 / speed}, {"name", "Hauptstraße"},
        {"maneuver", QJsonObject {{"type", "turn"}, {"modifier", turn}, {"location", QJsonArray {fromLon, toLat}}}},
        {"intersections", QJsonArray {QJsonObject {{"location", QJsonArray {fromLon, toLat}}, {"lanes", lanes(true)}}}},
        {"voiceInstructions", QJsonArray {
            voice(qMin(300.0, leg2), QStringLiteral("In 300 Metern haben Sie Ihr Ziel erreicht.")),
        }},
    });
    steps.append(QJsonObject {
        {"distance", 0}, {"duration", 0}, {"name", "Hauptstraße"},
        {"maneuver", QJsonObject {{"type", "arrive"}, {"location", QJsonArray {toLon, toLat}}}},
        {"intersections", QJsonArray {}},
        {"voiceInstructions", QJsonArray {voice(0, QStringLiteral("Sie haben Ihr Ziel erreicht."))}},
    });

    const QJsonObject route {
        {"distance", leg1 + leg2},
        {"duration", (leg1 + leg2) / speed},
        {"geometry", QString::fromLatin1(polyline6::encode(line))},
        {"legs", QJsonArray {QJsonObject {{"steps", steps}}}},
    };
    return QJsonDocument(QJsonObject {{"code", "Ok"}, {"routes", QJsonArray {route}}}).toJson(QJsonDocument::Compact);
}
#endif
