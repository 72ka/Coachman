// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TileStore.h"

#include "Task.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>

#include <algorithm>

namespace {
const char kIndex[] = "https://tiles.openfreemap.org/planet";
constexpr int kInMemory = 48;
constexpr qint64 kRetryMs = 15000;
constexpr qint64 kFreshDays = 60;                 // roads change slowly
constexpr qint64 kMaxStorage = 400 * 1024 * 1024; // some thousand tiles

void save(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(qCompress(data));
        file.commit();
    }
}
} // namespace

TileStore::TileStore(const QString &dir, QNetworkAccessManager *net, QObject *parent)
    : QObject(parent), m_dir(dir), m_net(net)
{
    m_pool.setMaxThreadCount(2);
    if (net)
        trim();
}

TileStore::~TileStore()
{
    m_pool.waitForDone();
}

QString TileStore::path(const TileKey &k) const
{
    return QStringLiteral("%1/%2/%3/%4").arg(m_dir).arg(k.z).arg(k.x).arg(k.y);
}

TilePtr TileStore::get(const TileKey &key)
{
    const auto it = m_memory.find(key);
    if (it != m_memory.end()) {
        it->used = ++m_clock;
        return it->tile;
    }
    if (!m_pending.contains(key)
        && QDateTime::currentMSecsSinceEpoch() - m_failed.value(key, 0) > kRetryMs) {
        m_pending.insert(key);
        load(key);
    }
    return TilePtr();
}

void TileStore::load(const TileKey &key)
{
    struct Result
    {
        QSharedPointer<VectorTile> tile;
        bool old = false;
    };
    const auto result = QSharedPointer<Result>::create();
    const QString file = path(key);
    Task::run(&m_pool, this,
              [result, file] {
                  QFile f(file);
                  if (!f.open(QIODevice::ReadOnly))
                      return;
                  const auto tile = QSharedPointer<VectorTile>::create();
                  const QByteArray data = qUncompress(f.readAll());
                  if (!VectorTile::decode(data, tile.data()))
                      return;
                  result->tile = tile;
                  result->old = QFileInfo(file).lastModified().daysTo(QDateTime::currentDateTime()) > kFreshDays;
              },
              [this, result, key] {
                  if (result->tile) {
                      Entry e;
                      e.tile = result->tile;
                      e.used = ++m_clock;
                      m_memory.insert(key, e);
                      m_pending.remove(key);
                      m_failed.remove(key);
                      while (m_memory.size() > kInMemory) {
                          auto oldest = m_memory.begin();
                          for (auto it = m_memory.begin(); it != m_memory.end(); ++it)
                              if (it->used < oldest->used)
                                  oldest = it;
                          m_memory.erase(oldest);
                      }
                      emit loaded();
                      if (result->old && m_net)
                          download(key, false); // for next time
                  } else if (m_net) {
                      download(key, true);
                  } else {
                      m_pending.remove(key);
                      m_failed.insert(key, QDateTime::currentMSecsSinceEpoch());
                  }
              });
}

void TileStore::findTiles()
{
    if (m_finding || QDateTime::currentMSecsSinceEpoch() - m_findFailed < kRetryMs)
        return;
    m_finding = true;
    QNetworkRequest req((QUrl(QString::fromLatin1(kIndex))));
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_finding = false;
        m_url = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("tiles")).toArray().first().toString();
        if (m_url.isEmpty()) {
            m_findFailed = QDateTime::currentMSecsSinceEpoch();
            if (!m_complained)
                emit logLine(QStringLiteral("Map: could not reach the tile server: ") + reply->errorString());
            m_complained = true;
        }
        startWaiting();
    });
}

void TileStore::startWaiting()
{
    const QVector<TileKey> waiting = m_waiting;
    m_waiting.clear();
    for (const TileKey &k : waiting) {
        if (!m_url.isEmpty()) {
            download(k, true);
        } else {
            m_pending.remove(k);
            m_failed.insert(k, QDateTime::currentMSecsSinceEpoch());
        }
    }
    nextPrefetch();
}

void TileStore::download(const TileKey &key, bool keepInMemory)
{
    if (m_url.isEmpty()) {
        findTiles();
        if (!keepInMemory)
            return;
        if (m_finding) {
            m_waiting.append(key);
        } else {
            m_pending.remove(key);
            m_failed.insert(key, QDateTime::currentMSecsSinceEpoch());
        }
        return;
    }
    QString url = m_url;
    url.replace(QLatin1String("{z}"), QString::number(key.z)).replace(QLatin1String("{x}"), QString::number(key.x))
        .replace(QLatin1String("{y}"), QString::number(key.y));
    QNetworkReply *reply = m_net->get(QNetworkRequest(QUrl(url)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, keepInMemory] {
        reply->deleteLater();
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QByteArray data = reply->readAll();
        const QString file = path(key);
        if (!keepInMemory) {
            m_prefetching = qMax(0, m_prefetching - 1);
            if (ok)
                Task::run(&m_pool, this, [file, data] { save(file, data); }, [] {});
            nextPrefetch();
            return;
        }
        if (!ok) {
            m_pending.remove(key);
            m_failed.insert(key, QDateTime::currentMSecsSinceEpoch());
            if (!m_complained)
                emit logLine(QStringLiteral("Map: a tile did not load: ") + reply->errorString());
            m_complained = true;
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404)
                m_url.clear(); // a new map came out: ask again where it is
            return;
        }
        m_complained = false;
        Task::run(&m_pool, this, [file, data] { save(file, data); }, [this, key, file] {
            if (QFileInfo::exists(file)) {
                load(key);
            } else {
                m_pending.remove(key);
                m_failed.insert(key, QDateTime::currentMSecsSinceEpoch());
            }
        });
    });
}

void TileStore::findStored(const QVector<TileKey> &keys, const QStringList &kinds,
                           const std::function<void(const QVector<Found> &)> &answer)
{
    const auto found = QSharedPointer<QVector<Found>>::create();
    QVector<QPair<TileKey, QString>> files;
    for (const TileKey &k : keys)
        files.append(qMakePair(k, path(k)));
    Task::run(&m_pool, this,
              [found, files, kinds] {
                  for (const auto &file : files) {
                      QFile f(file.second);
                      if (!f.open(QIODevice::ReadOnly))
                          continue;
                      const double side = 1.0 / (1 << file.first.z);
                      for (const VectorTile::Poi &p : VectorTile::pois(qUncompress(f.readAll()))) {
                          const QStringList kind = p.kind.split(QLatin1Char(' '));
                          if (std::any_of(kinds.constBegin(), kinds.constEnd(), [&](const QString &k) { return kind.contains(k); }))
                              found->append({p.text, (QPointF(file.first.x, file.first.y) + p.at) * side});
                      }
                  }
              },
              [found, answer] { answer(*found); });
}

void TileStore::prefetch(const QVector<TileKey> &keys)
{
    if (!m_net)
        return;
    m_prefetch = keys;
    nextPrefetch();
}

void TileStore::nextPrefetch()
{
    if (m_prefetch.isEmpty() || !m_net)
        return;
    if (m_url.isEmpty()) {
        findTiles(); // comes back here
        return;
    }
    while (!m_prefetch.isEmpty() && m_prefetching < 2) {
        const TileKey k = m_prefetch.takeFirst();
        if (QFileInfo::exists(path(k)) || m_pending.contains(k))
            continue;
        ++m_prefetching;
        download(k, false);
    }
}

// Drops the tiles that were stored longest ago once there are too many.
void TileStore::trim()
{
    const QString dir = m_dir;
    Task::run(&m_pool, this, [dir] {
        QFileInfoList files;
        qint64 total = 0;
        QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            files.append(it.fileInfo());
            total += it.fileInfo().size();
        }
        if (total <= kMaxStorage)
            return;
        std::sort(files.begin(), files.end(),
                  [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() < b.lastModified(); });
        for (const QFileInfo &f : files) {
            if (total <= kMaxStorage * 3 / 4)
                break;
            total -= f.size();
            QFile::remove(f.filePath());
        }
    }, [] {});
}
