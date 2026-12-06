#include "Navigator.h"

#include "GpsReceiver.h"
#include "RouteEngine.h"
#include "Speech.h"
#include "core/AppSettings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QTimer>
#include <QtMath>

#include <cmath>
#include <limits>

namespace {
constexpr double kEarth = 6371000.0;
constexpr double kOffRoute = 45.0;        // m neben der Route -> abgewichen
constexpr int kOffRouteFixes = 3;         // so viele Positionen hintereinander
constexpr qint64 kRerouteGapMs = 8000;    // nicht öfter neu berechnen
constexpr double kSimSpeedKmh = 60.0;

// Lokale ebene Projektion (Meter) um einen Bezugspunkt
struct Local {
    double kx;
    explicit Local(double lat) : kx(qCos(qDegreesToRadians(lat))) {}
    QPointF operator()(const QPointF &ll) const
    {
        return QPointF(qDegreesToRadians(ll.y()) * kx * kEarth, qDegreesToRadians(ll.x()) * kEarth);
    }
};

double distance(const QPointF &a, const QPointF &b)   // (lat, lon)
{
    const Local proj(a.x());
    const QPointF pa = proj(a), pb = proj(b);
    return std::hypot(pa.x() - pb.x(), pa.y() - pb.y());
}

double bearing(const QPointF &a, const QPointF &b)
{
    const double la1 = qDegreesToRadians(a.x()), la2 = qDegreesToRadians(b.x());
    const double dl = qDegreesToRadians(b.y() - a.y());
    const double y = qSin(dl) * qCos(la2);
    const double x = qCos(la1) * qSin(la2) - qSin(la1) * qCos(la2) * qCos(dl);
    return std::fmod(qRadiansToDegrees(std::atan2(y, x)) + 360.0, 360.0);
}

double angleDiff(double a, double b)
{
    const double d = std::fmod(std::abs(a - b), 360.0);
    return d > 180.0 ? 360.0 - d : d;
}

// Symbol für Manöver/Spur: Rechts-Varianten als Datei, links gespiegelt
void iconFor(const QString &type, const QString &modifier, QString *icon, bool *mirror)
{
    *mirror = modifier.contains(QLatin1String("left"));
    if (type == QLatin1String("arrive")) {
        *icon = QStringLiteral("turn-arrive");
        *mirror = false;
        return;
    }
    if (type.contains(QLatin1String("roundabout")) || type.contains(QLatin1String("rotary"))) {
        *icon = QStringLiteral("turn-roundabout");
        *mirror = false;
        return;
    }
    if (type == QLatin1String("merge")) {
        *icon = QStringLiteral("turn-merge");
        return;
    }
    if (type == QLatin1String("fork") || type == QLatin1String("off ramp")) {
        *icon = QStringLiteral("turn-fork");
        return;
    }
    if (modifier == QLatin1String("uturn"))
        *icon = QStringLiteral("turn-uturn");
    else if (modifier.startsWith(QLatin1String("sharp")))
        *icon = QStringLiteral("turn-sharp");
    else if (modifier.startsWith(QLatin1String("slight")))
        *icon = QStringLiteral("turn-slight");
    else if (modifier == QLatin1String("right") || modifier == QLatin1String("left"))
        *icon = QStringLiteral("turn-right");
    else {
        *icon = QStringLiteral("turn-straight");
        *mirror = false;
    }
}

QVariantMap laneEntry(const QStringList &indications, bool active, const QString &modifier)
{
    QString pick = indications.isEmpty() ? QStringLiteral("straight") : indications.first();
    if (active && indications.contains(modifier))
        pick = modifier;
    if (pick == QLatin1String("none"))
        pick = QStringLiteral("straight");
    QString icon;
    bool mirror = false;
    iconFor(QStringLiteral("turn"), pick, &icon, &mirror);
    return QVariantMap {{"icon", icon}, {"mirror", mirror}, {"active", active}};
}
} // namespace

Navigator::Navigator(GpsReceiver *gps, Speech *speech, AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_gps(gps)
    , m_speech(speech)
    , m_settings(settings)
    , m_thread(new QThread)
    , m_engine(new RouteEngine)
    , m_available(RouteEngine::available())
{
    m_engine->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_engine, &QObject::deleteLater);
    connect(this, &Navigator::requestRoute, m_engine, &RouteEngine::request);
    connect(m_engine, &RouteEngine::finished, this, &Navigator::onRouteFinished);
    m_thread->setObjectName(QStringLiteral("routing"));
    m_thread->start(QThread::LowPriority);

    connect(m_gps, &GpsReceiver::positionChanged, this, &Navigator::onPosition);

    m_arrivedTimer = new QTimer(this);
    m_arrivedTimer->setSingleShot(true);
    m_arrivedTimer->setInterval(10000);
    connect(m_arrivedTimer, &QTimer::timeout, this, &Navigator::stop);

    // Karten werden evtl. erst nach dem Start per LAN aufgespielt
    if (!m_available) {
        auto *probe = new QTimer(this);
        probe->setInterval(15000);
        connect(probe, &QTimer::timeout, this, [this, probe] {
            const bool avail = RouteEngine::available();
            if (avail != m_available) {
                m_available = avail;
                emit availableChanged();
                if (m_available)
                    probe->stop();
            }
        });
        probe->start();
    }
}

Navigator::~Navigator()
{
    m_shuttingDown.store(true, std::memory_order_relaxed);
    if (m_engine) {
        m_engine->cancel();
        disconnect(m_engine, nullptr, this, nullptr);
    }
    if (m_thread) {
        connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
        m_thread->quit();
        if (m_thread->wait(3000))
            delete m_thread;
        m_thread = nullptr;
    }
}

bool Navigator::available() const
{
    return m_available;
}

bool Navigator::setState(const QString &state, const QString &error)
{
    if (m_state == state && m_error == error)
        return false;
    m_state = state;
    m_error = error;
    emit stateChanged();
    return true;
}

void Navigator::clearRoute()
{
    m_shape.clear();
    m_cum.clear();
    m_shapeVariant.clear();
    m_steps.clear();
    m_total = 0;
    m_segment = 0;
    m_along = 0;
    m_simAlong = 0;
    m_offRouteCount = 0;
    m_step = -1;
}

void Navigator::navigateTo(double lat, double lon, const QString &name)
{
    m_arrivedTimer->stop();
    if (m_simTimer)
        m_simTimer->stop();
    m_simAlong = 0;
    const bool nameChanged = (m_destName != name);
    m_destLat = lat;
    m_destLon = lon;
    m_destName = name;
    m_lastAnnouncement.clear();
    startRouting(false, nameChanged);
}

void Navigator::startRouting(bool reroute, bool forceNotify)
{
    double fromLat = m_gps->latitude(), fromLon = m_gps->longitude();
    double heading = m_gps->speedKmh() > 5 ? m_gps->heading() : -1;
    if (!m_gps->fix()) {
#ifdef RHU_HAVE_VALHALLA
        if (!reroute) {
            setSimulating(false);
            if (!m_shape.isEmpty()) {
                clearRoute();
                emit routeChanged();
            }
        }
        setState(QStringLiteral("error"), tr("Kein GPS"));
        return;
#else
        // Desktop ohne Empfänger: Start am Linzer Hauptplatz, Testfahrt
        fromLat = 48.30570;
        fromLon = 14.28650;
        heading = -1;
        m_simulating = true;
#endif
    }
    const bool avail = RouteEngine::available();
    if (avail != m_available) {
        m_available = avail;
        emit availableChanged();
    }
    if (!avail) {
        if (!reroute) {
            setSimulating(false);
            if (!m_shape.isEmpty()) {
                clearRoute();
                emit routeChanged();
            }
        }
        setState(QStringLiteral("error"), tr("Keine Kartendaten"));
        return;
    }
    m_rerouting = reroute;
    m_lastRequestTimer.restart();
    if (!reroute) {
        if (!setState(QStringLiteral("routing")) && forceNotify)
            emit stateChanged();
    } else {
        emit stateChanged();
    }
    emit requestRoute(++m_requestId, fromLat, fromLon, heading, m_destLat, m_destLon);
}

void Navigator::onRouteFinished(int id, const QByteArray &json, const QString &error)
{
    if (m_shuttingDown.load(std::memory_order_relaxed) || id != m_requestId || m_state == QLatin1String("idle"))
        return;
    const bool wasReroute = m_rerouting;
    m_rerouting = false;

    const QJsonObject root = QJsonDocument::fromJson(json).object();
    const QJsonArray routes = root.value(QLatin1String("routes")).toArray();
    if (!error.isEmpty() || routes.isEmpty()) {
        if (wasReroute) {   // alte Route behalten, später erneut versuchen
            emit stateChanged();
            return;
        }
        setSimulating(false);
        if (!m_shape.isEmpty()) {
            clearRoute();
            emit routeChanged();
        }
        setState(QStringLiteral("error"), tr("Keine Route"));
        return;
    }
    const QJsonObject route = routes.first().toObject();

    // Geometrie vorab dekodieren und validieren
    const auto points = polyline6::decode(route.value(QLatin1String("geometry")).toString().toLatin1());
    if (points.size() < 2) {
        if (wasReroute) {
            emit stateChanged();
            return;
        }
        setSimulating(false);
        if (!m_shape.isEmpty()) {
            clearRoute();
            emit routeChanged();
        }
        setState(QStringLiteral("error"), tr("Keine Route"));
        return;
    }

    QList<QPointF> newShape;
    QList<double> newCum;
    QVariantList newShapeVariant;
    newShape.reserve(points.size());
    newCum.reserve(points.size());
    newShapeVariant.reserve(points.size());
    double cum = 0;
    for (int i = 0; i < points.size(); ++i) {
        const QPointF p(points[i].lat, points[i].lon);
        if (i > 0)
            cum += distance(newShape.last(), p);
        newShape.append(p);
        newCum.append(cum);
        newShapeVariant.append(QPointF(p.y(), p.x()));
    }

    // Schritte (OSRM: Manöver von Schritt i liegt an dessen Anfang)
    QList<Step> newSteps;
    double start = 0;
    const QJsonArray legs = route.value(QLatin1String("legs")).toArray();
    for (const auto &legValue : legs) {
        const QJsonArray steps = legValue.toObject().value(QLatin1String("steps")).toArray();
        for (const auto &stepValue : steps) {
            const QJsonObject s = stepValue.toObject();
            const QJsonObject man = s.value(QLatin1String("maneuver")).toObject();
            Step step;
            step.start = start;
            step.end = start + s.value(QLatin1String("distance")).toDouble();
            step.duration = s.value(QLatin1String("duration")).toDouble();
            step.type = man.value(QLatin1String("type")).toString();
            step.modifier = man.value(QLatin1String("modifier")).toString();
            step.exit = man.value(QLatin1String("exit")).toInt();
            step.name = s.value(QLatin1String("name")).toString();
            // Banner: beschreibt das Manöver am Ende dieses Schritts
            const QJsonArray banners = s.value(QLatin1String("bannerInstructions")).toArray();
            if (!banners.isEmpty())
                step.banner = banners.first().toObject().value(QLatin1String("primary")).toObject().value(QLatin1String("text")).toString();
            for (const auto &bv : banners) {
                const QJsonObject b = bv.toObject();
                const QJsonArray comps = b.value(QLatin1String("sub")).toObject().value(QLatin1String("components")).toArray();
                for (const auto &c : comps) {
                    const QJsonObject comp = c.toObject();
                    if (comp.value(QLatin1String("type")).toString() != QLatin1String("lane"))
                        continue;
                    QStringList dirs;
                    for (const auto &dv : comp.value(QLatin1String("directions")).toArray())
                        dirs << dv.toString();
                    step.lanes.append(laneEntry(dirs, comp.value(QLatin1String("active")).toBool(),
                                                comp.value(QLatin1String("active_direction")).toString()));
                }
                if (!step.lanes.isEmpty())
                    break;
            }
            // Spuren am Manöverpunkt (stehen bei OSRM im ersten Knoten)
            const QJsonArray inter = s.value(QLatin1String("intersections")).toArray();
            if (!inter.isEmpty()) {
                const QJsonArray lanes = inter.first().toObject().value(QLatin1String("lanes")).toArray();
                QVariantList laneList;
                for (const auto &lv : lanes) {
                    const QJsonObject l = lv.toObject();
                    QStringList dirs;
                    for (const auto &dv : l.value(QLatin1String("indications")).toArray())
                        dirs << dv.toString();
                    laneList.append(laneEntry(dirs, l.value(QLatin1String("valid")).toBool(), step.modifier));
                }
                // gehört zum Manöver dieses Schritts -> beim vorherigen Schritt anzeigen
                if (!laneList.isEmpty() && !newSteps.isEmpty() && newSteps.last().lanes.isEmpty())
                    newSteps.last().lanes = laneList;
            }
            for (const auto &vv : s.value(QLatin1String("voiceInstructions")).toArray()) {
                const QJsonObject v = vv.toObject();
                step.voices.append({v.value(QLatin1String("distanceAlongGeometry")).toDouble(),
                                    v.value(QLatin1String("announcement")).toString(), false});
            }
            newSteps.append(step);
            start = step.end;
        }
    }
    if (newSteps.isEmpty()) {
        if (wasReroute) {
            emit stateChanged();
            return;
        }
        setSimulating(false);
        if (!m_shape.isEmpty()) {
            clearRoute();
            emit routeChanged();
        }
        setState(QStringLiteral("error"), tr("Keine Route"));
        return;
    }

    m_shape = std::move(newShape);
    m_cum = std::move(newCum);
    m_shapeVariant = std::move(newShapeVariant);
    m_steps = std::move(newSteps);
    m_total = m_cum.isEmpty() ? 0 : m_cum.last();
    // Schrittlängen auf die Geometrie-Länge skalieren (Rundungen)
    if (start > 0 && m_total > 0) {
        const double k = m_total / start;
        for (Step &st : m_steps) {
            st.start *= k;
            st.end *= k;
            for (Voice &v : st.voices)
                v.before *= k;
        }
    }

    m_segment = 0;
    m_along = 0;
    m_simAlong = 0;
    m_offRouteCount = 0;
    m_step = -1;

    // Beim Neuberechnen nicht die Startansage wiederholen
    if (wasReroute && !m_steps.isEmpty())
        for (Voice &v : m_steps.first().voices)
            if (v.before > m_steps.first().end - 50)
                v.spoken = true;

    const bool wasSim = simulating();
    if (m_simulating) {
        if (!m_simTimer) {
            m_simTimer = new QTimer(this);
            m_simTimer->setInterval(200);
            connect(m_simTimer, &QTimer::timeout, this, &Navigator::simulateStep);
        }
        m_simTimer->start();
    }
    emit routeChanged();
    if (!setState(QStringLiteral("active")) && (wasReroute || simulating() != wasSim))
        emit stateChanged();

    updateProgress(0);
    if (m_gps->fix() && !m_simulating)
        onPosition();
}

void Navigator::stop()
{
    m_arrivedTimer->stop();
    setSimulating(false);
    ++m_requestId;
    clearRoute();
    m_rerouting = false;
    m_destName.clear();
    m_destLat = 0;
    m_destLon = 0;
    m_lastAnnouncement.clear();
    emit routeChanged();
    setState(QStringLiteral("idle"));
}

void Navigator::repeatAnnouncement()
{
    if (!m_lastAnnouncement.isEmpty())
        m_speech->say(m_lastAnnouncement);
}

void Navigator::onPosition()
{
    if (m_state != QLatin1String("active") || m_shape.size() < 2 || !m_gps->fix())
        return;
    const QPointF pos(m_gps->latitude(), m_gps->longitude());
    const Local proj(pos.x());
    const QPointF p = proj(pos);
    const bool checkHeading = m_gps->speedKmh() >= 5.0;
    const double gpsHeading = m_gps->heading();
    const double offRouteLimit = kOffRoute + qMin(30.0, m_gps->speedKmh() * 0.3);

    auto nearest = [&](int from, int to, bool requireHeading, int *seg, double *t) {
        double best = std::numeric_limits<double>::max();
        for (int i = qMax(0, from); i < qMin(int(m_shape.size()) - 1, to); ++i) {
            const QPointF a = proj(m_shape[i]), b = proj(m_shape[i + 1]);
            const QPointF ab = b - a;
            const double len2 = QPointF::dotProduct(ab, ab);
            if (requireHeading) {
                if (len2 <= 1e-4)
                    continue;
                if (angleDiff(bearing(m_shape[i], m_shape[i + 1]), gpsHeading) > 70.0)
                    continue;
            }
            double u = len2 > 0 ? QPointF::dotProduct(p - a, ab) / len2 : 0;
            u = qBound(0.0, u, 1.0);
            const QPointF c = a + ab * u;
            const double d = std::hypot(p.x() - c.x(), p.y() - c.y());
            if (d < best) {
                best = d;
                *seg = i;
                *t = u;
            }
        }
        return best;
    };

    int seg = m_segment;
    double t = 0;
    double dist = nearest(m_segment - 2, m_segment + 80, checkHeading, &seg, &t);
    if (dist > offRouteLimit)
        dist = nearest(0, int(m_shape.size()), checkHeading, &seg, &t);

    if (dist > offRouteLimit) {
        if (++m_offRouteCount >= kOffRouteFixes && !m_rerouting
            && (!m_lastRequestTimer.isValid() || m_lastRequestTimer.elapsed() > kRerouteGapMs)) {
            m_offRouteCount = 0;
            startRouting(true);
        }
        return;
    }
    m_offRouteCount = 0;
    m_segment = seg;
    double along = m_cum[seg] + t * (m_cum[seg + 1] - m_cum[seg]);
    // GPS-Rauschen: kleine Rücksprünge (< 15 m) ignorieren
    if (along < m_along && m_along - along < 15.0)
        along = m_along;
    updateProgress(along);
}

void Navigator::updateProgress(double along)
{
    if (m_steps.isEmpty())
        return;
    m_along = along;

    int step = 0;
    while (step < m_steps.size() - 1 && m_steps[step].end <= along)
        ++step;
    const Step &cur = m_steps[step];
    const Step *next = step + 1 < m_steps.size() ? &m_steps[step + 1] : nullptr;

    if (step != m_step)
        m_step = step;

    m_maneuverDistance = qMax(0.0, cur.end - along);
    if (next) {
        iconFor(next->type, next->modifier, &m_icon, &m_mirror);
        m_text = !cur.banner.isEmpty() ? cur.banner : (!next->name.isEmpty() ? next->name : QString());
        if (next->type == QLatin1String("arrive"))
            m_text = m_destName.isEmpty() ? tr("Ziel") : m_destName;
        m_detail = next->exit > 0 ? tr("%1. Ausfahrt").arg(next->exit) : QString();
    } else {
        iconFor(QStringLiteral("arrive"), QString(), &m_icon, &m_mirror);
        m_text = m_destName.isEmpty() ? tr("Ziel") : m_destName;
        m_detail.clear();
    }
    m_lanes = cur.lanes;
    m_street = cur.name;

    // Restzeit: Rest des aktuellen Schritts anteilig + alle folgenden
    double time = 0;
    const double curLen = cur.end - cur.start;
    time += curLen > 0 ? cur.duration * qMax(0.0, cur.end - along) / curLen : 0;
    for (int i = step + 1; i < m_steps.size(); ++i)
        time += m_steps[i].duration;
    m_remainingDistance = qMax(0.0, m_total - along);
    m_remainingTime = time;
    m_eta = QDateTime::currentDateTime().addSecs(qint64(time));

    // Ansagen: die nächste fällige (die mit dem kleinsten Abstand)
    Step &mut = m_steps[step];
    Voice *due = nullptr;
    for (Voice &v : mut.voices) {
        if (!v.spoken && m_maneuverDistance <= v.before + 5) {
            v.spoken = true;
            if (!due || v.before < due->before)
                due = &v;
        }
    }
    if (due) {
        m_lastAnnouncement = due->text;
        if (m_settings->navVoice)
            m_speech->say(due->text);
    }

    emit progressChanged();

    // Angekommen
    if (m_remainingDistance < 20 && m_state == QLatin1String("active")) {
        if (!m_steps.last().voices.isEmpty() && !m_steps.last().voices.first().spoken) {
            Voice &v = m_steps.last().voices.first();
            v.spoken = true;
            m_lastAnnouncement = v.text;
            if (m_settings->navVoice)
                m_speech->say(v.text);
        }
        setSimulating(false);
        setState(QStringLiteral("arrived"));
        m_arrivedTimer->start();
    }
}

QPointF Navigator::pointAt(double along, double *heading) const
{
    int i = 0;
    while (i < m_cum.size() - 2 && m_cum[i + 1] < along)
        ++i;
    const double len = m_cum[i + 1] - m_cum[i];
    const double u = len > 0 ? qBound(0.0, (along - m_cum[i]) / len, 1.0) : 0;
    const QPointF a = m_shape[i], b = m_shape[i + 1];
    *heading = bearing(a, b);
    return a + (b - a) * u;
}

void Navigator::setSimulating(bool on)
{
    const bool wasSim = simulating();
    if (!on) {
        m_simulating = false;
        if (m_simTimer) {
            m_simTimer->stop();
            m_simTimer->deleteLater();
            m_simTimer = nullptr;
            m_gps->stopSimulation();
        }
        if (simulating() != wasSim)
            emit stateChanged();
        return;
    }
    m_simulating = true;
    if (m_shape.size() < 2)
        return;   // startet, sobald die Route da ist
    if (!m_simTimer) {
        m_simTimer = new QTimer(this);
        m_simTimer->setInterval(200);
        connect(m_simTimer, &QTimer::timeout, this, &Navigator::simulateStep);
    }
    m_simAlong = m_along;
    m_simTimer->start();
    if (simulating() != wasSim)
        emit stateChanged();
}

void Navigator::simulateStep()
{
    if (m_shape.size() < 2)
        return;
    m_simAlong = qMin(m_total, m_simAlong + kSimSpeedKmh / 3.6 * m_simTimer->interval() / 1000.0);
    double heading = 0;
    const QPointF p = pointAt(m_simAlong, &heading);
    m_gps->setSimulatedFix(p.x(), p.y(), kSimSpeedKmh, heading);
}
