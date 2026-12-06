#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

#include <atomic>
#include <memory>

class GpsReceiver;
class QThread;
class PlaceSearchWorker;

// Offline-Zielsuche: Orte, Straßen, Adressen, Tankstellen usw. aus
// <maps>/places.db (SQLite FTS4, erzeugt von tools/build-mapdata.sh).
// Treffer werden nach Rang und Entfernung zur aktuellen Position sortiert.
class PlaceSearch : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)   // [{name, detail, kind, lat, lon, distance}]
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)

public:
    PlaceSearch(GpsReceiver *gps, QObject *parent = nullptr);
    ~PlaceSearch() override;

    QVariantList results() const { return m_results; }
    bool busy() const { return m_pending > 0; }
    bool available() const;

    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void clear();

    // für Suche und Index gleich: Kleinbuchstaben, ß -> ss, Akzente weg, "str." -> "strasse"
    static QString normalize(const QString &text);

signals:
    void resultsChanged();
    void busyChanged();
    void availableChanged();
    void query(int id, const QString &match, double lat, double lon);

private:
    void onResults(int id, const QVariantList &results);

    GpsReceiver *m_gps;
    std::shared_ptr<std::atomic<int>> m_latestSeq;
    QThread *m_thread;
    PlaceSearchWorker *m_worker;
    QVariantList m_results;
    int m_id = 0;
    int m_pending = 0;
};

class PlaceSearchWorker : public QObject
{
    Q_OBJECT
public:
    explicit PlaceSearchWorker(std::shared_ptr<std::atomic<int>> latestSeq, QObject *parent = nullptr);
    ~PlaceSearchWorker() override;

public slots:
    void run(int id, const QString &match, double lat, double lon);
signals:
    void done(int id, const QVariantList &results);
private:
#ifdef RHU_HAVE_QTSQL
    bool open();
    bool m_open = false;
#endif
    std::shared_ptr<std::atomic<int>> m_latestSeq;
};
