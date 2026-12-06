#include "PlaceSearch.h"

#include "GpsReceiver.h"

#include <QRegularExpression>
#include <QThread>
#include <QtMath>

#ifdef RHU_HAVE_QTSQL
#include "RouteEngine.h"

#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#endif

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
#ifdef RHU_HAVE_QTSQL
const QString kConn = QStringLiteral("places");

QString dbPath()
{
    return RouteEngine::mapsDir() + QStringLiteral("/places.db");
}
#endif

double distanceKm(double lat1, double lon1, double lat2, double lon2)
{
    const double kx = qCos(qDegreesToRadians((lat1 + lat2) / 2));
    const double dx = (lon2 - lon1) * kx, dy = lat2 - lat1;
    return std::sqrt(dx * dx + dy * dy) * 111.32;
}

struct Candidate {
    QString name;
    QString detail;
    int kind = 0;
    double lat = 0;
    double lon = 0;
    double rank = 0;
    double distanceM = 0;
    double score = 0;
};

#ifndef RHU_HAVE_QTSQL
// Desktop ohne Datenbank: ein paar Orte zum Testen der Oberfläche
struct DemoPlace { const char *name, *detail; int kind; double lat, lon; };
const DemoPlace kDemoPlaces[] = {
    {"Linz", "Oberösterreich", 1, 48.30639, 14.28611},
    {"Linz Hauptbahnhof", "Bahnhofplatz, 4020 Linz", 4, 48.29000, 14.29130},
    {"Landstraße", "4020 Linz", 2, 48.30080, 14.29070},
    {"Wien", "Österreich", 1, 48.20849, 16.37208},
    {"Graz", "Steiermark", 1, 47.07071, 15.43950},
    {"Salzburg", "Salzburg", 1, 47.80949, 13.05501},
    {"Wels", "Oberösterreich", 1, 48.16667, 14.03333},
    {"Steyr", "Oberösterreich", 1, 48.03889, 14.42139},
    {"Hauptstraße 12", "4040 Linz", 3, 48.31560, 14.28480},
    {"Tankstelle Linz Süd", "Wiener Straße, 4030 Linz", 4, 48.25560, 14.31950},
};
#endif
} // namespace

QString PlaceSearch::normalize(const QString &text)
{
    static const QRegularExpression reStr(QStringLiteral("str\\.(?=\\s|$)"));
    static const QRegularExpression reNonWord(QStringLiteral("[^\\p{L}\\p{N}]+"));

    QString s = text.toLower();
    s.replace(QChar(0x00DF), QLatin1String("ss"));
    const QString nfkd = s.normalized(QString::NormalizationForm_KD);
    QString folded;
    folded.reserve(nfkd.size());
    for (const QChar c : nfkd) {
        if (c.category() != QChar::Mark_NonSpacing)
            folded.append(c);
    }
    folded.replace(reStr, QStringLiteral("strasse"));
    folded.replace(reNonWord, QStringLiteral(" "));
    return folded.simplified();
}

PlaceSearch::PlaceSearch(GpsReceiver *gps, QObject *parent)
    : QObject(parent)
    , m_gps(gps)
    , m_latestSeq(std::make_shared<std::atomic<int>>(0))
    , m_thread(new QThread)
    , m_worker(new PlaceSearchWorker(m_latestSeq))
{
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &PlaceSearch::query, m_worker, &PlaceSearchWorker::run);
    connect(m_worker, &PlaceSearchWorker::done, this, &PlaceSearch::onResults);
    m_thread->setObjectName(QStringLiteral("search"));
    m_thread->start(QThread::LowPriority);
}

PlaceSearch::~PlaceSearch()
{
    m_latestSeq->store(-1, std::memory_order_relaxed);
    if (m_worker)
        disconnect(m_worker, nullptr, this, nullptr);
    if (m_thread) {
        connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
        m_thread->quit();
        if (m_thread->wait(3000))
            delete m_thread;
        m_thread = nullptr;
    }
}

bool PlaceSearch::available() const
{
#ifdef RHU_HAVE_QTSQL
    return QFileInfo::exists(dbPath());
#else
    return true;
#endif
}

void PlaceSearch::search(const QString &text)
{
    const QString norm = normalize(text);
    if (norm.size() < 2) {
        clear();
        return;
    }
    // jedes Wort als Präfix: "haupt 12 linz" -> "haupt* 12* linz*"
    QStringList terms;
    for (const QString &w : norm.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        terms << w + QLatin1Char('*');
    const int seq = ++m_id;
    m_latestSeq->store(seq, std::memory_order_relaxed);
    const bool wasBusy = busy();
    ++m_pending;
    if (!wasBusy)
        emit busyChanged();
    const bool fix = m_gps->fix();
    emit query(seq, terms.join(QLatin1Char(' ')), fix ? m_gps->latitude() : 48.3, fix ? m_gps->longitude() : 14.3);
}

void PlaceSearch::clear()
{
    const int seq = ++m_id;
    m_latestSeq->store(seq, std::memory_order_relaxed);
    if (m_results.isEmpty())
        return;
    m_results.clear();
    emit resultsChanged();
}

void PlaceSearch::onResults(int id, const QVariantList &results)
{
    const bool wasBusy = busy();
    m_pending = qMax(0, m_pending - 1);
    if (busy() != wasBusy)
        emit busyChanged();
    if (id != m_id)
        return;   // veraltet (inzwischen weitergetippt)
    m_results = results;
    emit resultsChanged();
}

// ---- Worker (eigener Thread, eigene DB-Verbindung) ---------------------------------

PlaceSearchWorker::PlaceSearchWorker(std::shared_ptr<std::atomic<int>> latestSeq, QObject *parent)
    : QObject(parent)
    , m_latestSeq(std::move(latestSeq))
{
}

PlaceSearchWorker::~PlaceSearchWorker()
{
#ifdef RHU_HAVE_QTSQL
    if (m_open) {
        {
            QSqlDatabase db = QSqlDatabase::database(kConn, false);
            if (db.isOpen())
                db.close();
        }
        QSqlDatabase::removeDatabase(kConn);
        m_open = false;
    }
#endif
}

#ifdef RHU_HAVE_QTSQL
bool PlaceSearchWorker::open()
{
    if (m_open)
        return true;
    if (!QFileInfo::exists(dbPath()))
        return false;
    bool opened = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), kConn);
        db.setDatabaseName(dbPath());
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        opened = db.open();
        if (!opened)
            qWarning("Suche: %s", qPrintable(db.lastError().text()));
    }
    if (!opened) {
        QSqlDatabase::removeDatabase(kConn);
        return false;
    }
    m_open = true;
    return true;
}
#endif

void PlaceSearchWorker::run(int id, const QString &match, double lat, double lon)
{
    const int latest = m_latestSeq->load(std::memory_order_relaxed);
    if (latest < 0)
        return;   // Beenden
    if (id != latest) {
        emit done(id, {});
        return;
    }

    QList<Candidate> candidates;
#ifdef RHU_HAVE_QTSQL
    if (open()) {
        // Index ist nach Rang sortiert eingefügt -> die ersten Treffer sind die wichtigsten
        QSqlQuery q(QSqlDatabase::database(kConn));
        q.prepare(QStringLiteral(
            "SELECT p.name, p.detail, p.kind, p.lat, p.lon, p.rank FROM search s "
            "JOIN places p ON p.id = s.docid WHERE s.text MATCH ? LIMIT 4000"));
        q.addBindValue(match);
        if (q.exec()) {
            while (q.next()) {
                Candidate c;
                c.name = q.value(0).toString();
                c.detail = q.value(1).toString();
                c.kind = q.value(2).toInt();
                c.lat = q.value(3).toDouble();
                c.lon = q.value(4).toDouble();
                c.rank = q.value(5).toDouble();
                const double km = distanceKm(lat, lon, c.lat, c.lon);
                c.distanceM = km * 1000.0;
                c.score = c.rank - std::log10(1.0 + km) * 3.0;
                candidates.append(std::move(c));
            }
        } else {
            qWarning("Suche: %s", qPrintable(q.lastError().text()));
        }
    }
#else
    // Demo: alle Wörter müssen als Präfix eines Wortes vorkommen
    const QStringList terms = QString(match).remove(QLatin1Char('*')).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const DemoPlace &p : kDemoPlaces) {
        const QString name = QString::fromUtf8(p.name);
        const QString detail = QString::fromUtf8(p.detail);
        const QStringList words = PlaceSearch::normalize(name + QLatin1Char(' ') + detail).split(QLatin1Char(' '));
        const bool all = std::all_of(terms.begin(), terms.end(), [&](const QString &t) {
            return std::any_of(words.begin(), words.end(), [&](const QString &w) { return w.startsWith(t); });
        });
        if (!all)
            continue;
        Candidate c;
        c.name = name;
        c.detail = detail;
        c.kind = p.kind;
        c.lat = p.lat;
        c.lon = p.lon;
        c.rank = 10 - p.kind;
        const double km = distanceKm(lat, lon, c.lat, c.lon);
        c.distanceM = km * 1000.0;
        c.score = c.rank - std::log10(1.0 + km) * 3.0;
        candidates.append(std::move(c));
    }
#endif

    const int curLatest = m_latestSeq->load(std::memory_order_relaxed);
    if (curLatest < 0)
        return;
    if (id != curLatest) {
        emit done(id, {});
        return;
    }

    // Rang (Ort > Straße > Adresse > Ziel) mit Entfernung verrechnen
    const int limit = qMin<int>(candidates.size(), 30);
    std::partial_sort(candidates.begin(), candidates.begin() + limit, candidates.end(),
                      [](const Candidate &a, const Candidate &b) { return a.score > b.score; });

    QVariantList results;
    results.reserve(limit);
    for (int i = 0; i < limit; ++i) {
        const Candidate &c = candidates[i];
        results.append(QVariantMap {
            {QStringLiteral("name"), c.name},
            {QStringLiteral("detail"), c.detail},
            {QStringLiteral("kind"), c.kind},
            {QStringLiteral("lat"), c.lat},
            {QStringLiteral("lon"), c.lon},
            {QStringLiteral("rank"), c.rank},
            {QStringLiteral("distance"), c.distanceM},
            {QStringLiteral("score"), c.score},
        });
    }
    emit done(id, results);
}
