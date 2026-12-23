// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Gets map tiles from memory, from the phone's storage or from OpenFreeMap, and
// keeps the ones along a route so that the map survives a dead spot.
#pragma once

#include "VectorTile.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QSharedPointer>
#include <QStringList>
#include <QThreadPool>

#include <functional>

class QNetworkAccessManager;

struct TileKey
{
    int z = 0, x = 0, y = 0;
    bool operator==(const TileKey &o) const { return z == o.z && x == o.x && y == o.y; }
};
inline uint qHash(const TileKey &k, uint seed = 0) { return ::qHash(quint64(k.z) << 58 ^ quint64(k.x) << 29 ^ quint64(k.y), seed); }

using TilePtr = QSharedPointer<const VectorTile>;

class TileStore : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxZoom = 14;

    // net may be null: then only what is in dir.
    TileStore(const QString &dir, QNetworkAccessManager *net, QObject *parent = nullptr);
    ~TileStore();

    TilePtr get(const TileKey &key); // null, and loading, unless it is in memory
    void prefetch(const QVector<TileKey> &keys); // into storage, quietly
    struct Found
    {
        QString text;
        QPointF world;
    };
    // Looks for places of these kinds in the tiles that are in storage; asks nobody.
    void findStored(const QVector<TileKey> &keys, const QStringList &kinds,
                    const std::function<void(const QVector<Found> &)> &answer);
    bool loading() const { return !m_pending.isEmpty(); }

signals:
    void loaded();
    void logLine(const QString &line);

private:
    void load(const TileKey &key);
    void download(const TileKey &key, bool keepInMemory);
    void findTiles(); // asks where this week's tiles are
    void nextPrefetch();
    void startWaiting();
    void trim();
    QString path(const TileKey &key) const;

    struct Entry
    {
        TilePtr tile;
        quint64 used = 0;
    };

    QString m_dir;
    QNetworkAccessManager *m_net;
    QThreadPool m_pool;
    QHash<TileKey, Entry> m_memory;
    QSet<TileKey> m_pending;
    QHash<TileKey, qint64> m_failed; // when, to try again later
    QVector<TileKey> m_waiting;      // for findTiles()
    QVector<TileKey> m_prefetch;
    int m_prefetching = 0;
    QString m_url;
    bool m_finding = false;
    qint64 m_findFailed = 0;
    bool m_complained = false;
    quint64 m_clock = 0;
};
