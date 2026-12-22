// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Navigator.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QUrlQuery>

namespace {
constexpr int kRecent = 8;
constexpr qint64 kRerouteMs = 10000; // the servers are shared: do not ask more often
constexpr int kPrefetchTiles = 500;

const char kRouter[] = "https://routing.openstreetmap.de/routed-car/route/v1/driving/";
const char kGeocoder[] = "https://photon.komoot.io/api/";

QNetworkRequest request(const QUrl &url)
{
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::UserAgentHeader,
                QStringLiteral("Coachman/0.1 (Sailfish OS; +https://github.com/IsaakRichards/Coachman)"));
    return r;
}

bool usesMiles()
{
    return QLocale::system().measurementSystem() != QLocale::MetricSystem;
}

bool samePlace(const QVariantMap &a, const QVariantMap &b)
{
    return a.value(QStringLiteral("name")) == b.value(QStringLiteral("name"))
           && qAbs(a.value(QStringLiteral("lat")).toDouble() - b.value(QStringLiteral("lat")).toDouble()) < 1e-4
           && qAbs(a.value(QStringLiteral("lon")).toDouble() - b.value(QStringLiteral("lon")).toDouble()) < 1e-4;
}

LatLon placeAt(const QVariantMap &place)
{
    LatLon p;
    p.lat = place.value(QStringLiteral("lat")).toDouble();
    p.lon = place.value(QStringLiteral("lon")).toDouble();
    return p;
}

QString timeOfDay(const QDateTime &t)
{
    const QLocale locale = QLocale::system();
    QString format = locale.timeFormat(QLocale::ShortFormat);
    format.remove(QStringLiteral(":ss"));
    return locale.toString(t.time(), format);
}
} // namespace

Navigator::Navigator(const QString &tileDir, QNetworkAccessManager *net, QSettings *settings, QObject *parent)
    : QObject(parent), m_net(net), m_settings(settings), m_tiles(tileDir, net), m_map(&m_tiles, &m_follower),
      m_demoTimer(new QTimer(this))
{
    connect(&m_tiles, &TileStore::logLine, this, &Navigator::logLine);
    m_demoTimer->setInterval(1000);
    connect(m_demoTimer, &QTimer::timeout, this, &Navigator::demoStep);
    LatLon last;
    last.lat = m_settings->value(QStringLiteral("map/lat")).toDouble();
    last.lon = m_settings->value(QStringLiteral("map/lon")).toDouble();
    m_pos = last; // enough to search nearby
    m_map.setStart(last);
}

QString Navigator::distanceText(double metres, bool miles)
{
    if (miles) {
        const double feet = metres * 3.28084;
        if (feet < 1000)
            return tr("%1 ft").arg(qRound(feet / 50) * 50);
        const double mi = metres / 1609.344;
        return tr("%1 mi").arg(mi, 0, 'f', mi < 10 ? 1 : 0);
    }
    if (metres < 1000)
        return tr("%1 m").arg(metres < 100 ? qRound(metres / 10) * 10 : qRound(metres / 50) * 50);
    return tr("%1 km").arg(metres / 1000, 0, 'f', metres < 10000 ? 1 : 0);
}

NavState Navigator::state() const
{
    NavState s;
    const bool miles = usesMiles();
    if (m_map.hasFix() && m_speed >= 0)
        s.speed = miles ? tr("%1 mph").arg(qRound(m_speed * 2.23694)) : tr("%1 km/h").arg(qRound(m_speed * 3.6));
    s.message = m_message;
    if (!m_follower.active())
        return s;
    s.active = true;
    if (const RouteStep *step = m_follower.next()) {
        s.turn = step->turn;
        s.text = step->text;
        s.distance = distanceText(m_follower.metresToNext(), miles);
        const RouteStep *after = m_follower.next(1);
        if (after && after->start - step->start < 250)
            s.then = after->text;
    }
    const double seconds = m_follower.secondsLeft();
    const int minutes = qMax(1, qRound(seconds / 60));
    s.minutes = minutes < 60 ? tr("%1 min").arg(minutes) : tr("%1 h %2").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
    s.arrival = timeOfDay(QDateTime::currentDateTime().addSecs(qRound(seconds)));
    s.left = distanceText(m_follower.metresLeft(), miles);
    return s;
}

void Navigator::setMessage(const QString &text)
{
    m_message = text;
    if (!text.isEmpty())
        emit logLine(QStringLiteral("Map: ") + text);
    emit changed();
}

// ---- where we are ----

void Navigator::setPosition(double lat, double lon, double accuracy, double course, double speed)
{
    if (m_demo && m_follower.active())
        return;
    LatLon p;
    p.lat = lat;
    p.lon = lon;
    applyFix(p, accuracy, course, speed);
}

void Navigator::applyFix(const LatLon &pos, double accuracy, double course, double speed)
{
    if (!m_map.hasFix())
        emit logLine(QStringLiteral("Map: have a position, good to %1 m").arg(qRound(accuracy)));
    if (!m_demo && distanceMetres(pos, placeAt(m_settings->value(QStringLiteral("map/last")).toMap())) > 500) {
        m_settings->setValue(QStringLiteral("map/lat"), pos.lat);
        m_settings->setValue(QStringLiteral("map/lon"), pos.lon);
        m_settings->setValue(QStringLiteral("map/last"), QVariantMap{{QStringLiteral("lat"), pos.lat}, {QStringLiteral("lon"), pos.lon}});
    }
    m_pos = pos;
    m_course = course;
    m_speed = speed;
    m_accuracy = accuracy;
    const bool driving = m_follower.active();
    m_follower.update(pos, accuracy, speed > 2 ? course : -1);
    m_map.setFix(pos, accuracy, course, speed);

    if (m_wantRoute) {
        requestRoute();
    } else if (driving && m_follower.arrived()) {
        emit logLine(QStringLiteral("Map: arrived"));
        stop();
        m_message = tr("You have arrived");
        QTimer::singleShot(20000, this, [this] {
            if (m_message == tr("You have arrived"))
                setMessage(QString());
        });
    } else if (driving && m_follower.offRoute() && !m_routing
               && QDateTime::currentMSecsSinceEpoch() - m_lastRouteMs > kRerouteMs) {
        emit logLine(QStringLiteral("Map: left the route"));
        requestRoute();
    }
    emit changed();
}

void Navigator::setDemo(bool on)
{
    m_demo = on;
    if (!on)
        m_demoTimer->stop();
    else if (m_follower.active()) {
        m_demoAlong = m_follower.along();
        m_demoTimer->start();
    }
    emit changed();
}

// Drives along the route by itself, to try the map out without moving.
void Navigator::demoStep()
{
    if (!m_follower.active()) {
        m_demoTimer->stop();
        return;
    }
    const Route &r = m_follower.route();
    const double speed = qBound(8.0, r.seconds > 0 ? r.metres() / r.seconds : 13.0, 30.0);
    m_demoAlong = qMin(m_demoAlong + speed, r.metres());
    double course = 0;
    const LatLon at = fromWorld(r.at(m_demoAlong, &course));
    applyFix(at, 5, course, speed);
}

// ---- routes ----

void Navigator::go(const QVariantMap &place)
{
    if (!placeAt(place).valid())
        return;
    stop();
    m_destination = place;
    m_wantRoute = true;

    QVariantMap entry = place;
    entry.insert(QStringLiteral("kind"), QStringLiteral("recent"));
    QVariantList recent = m_settings->value(QStringLiteral("map/recent")).toList();
    for (int i = recent.size() - 1; i >= 0; --i)
        if (samePlace(recent[i].toMap(), entry))
            recent.removeAt(i);
    recent.prepend(entry);
    while (recent.size() > kRecent)
        recent.removeLast();
    m_settings->setValue(QStringLiteral("map/recent"), recent);
    emit placesChanged();

    if (m_map.hasFix())
        requestRoute();
    else
        setMessage(tr("Waiting for GPS"));
}

void Navigator::requestRoute()
{
    const LatLon to = placeAt(m_destination);
    m_wantRoute = false;
    m_routing = true;
    m_lastRouteMs = QDateTime::currentMSecsSinceEpoch();
    if (!m_follower.active())
        setMessage(tr("Finding a route…"));
    if (!m_net)
        return;
    const auto coordinate = [](double v) { return QString::number(v, 'f', 6); };
    QUrl url(QString::fromLatin1(kRouter) + coordinate(m_pos.lon) + QLatin1Char(',') + coordinate(m_pos.lat)
             + QLatin1Char(';') + coordinate(to.lon) + QLatin1Char(',') + coordinate(to.lat));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("overview"), QStringLiteral("full"));
    q.addQueryItem(QStringLiteral("geometries"), QStringLiteral("polyline6"));
    q.addQueryItem(QStringLiteral("steps"), QStringLiteral("true"));
    if (m_speed > 3 && m_course >= 0) // go on the way we are going
        q.addQueryItem(QStringLiteral("bearings"), QStringLiteral("%1,60;").arg(qRound(m_course) % 360));
    url.setQuery(q);
    const int id = ++m_routeRequest;
    QNetworkReply *reply = m_net->get(request(url));
    QTimer::singleShot(20000, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        if (id != m_routeRequest)
            return;
        const QByteArray body = reply->readAll();
        if (reply->error() != QNetworkReply::NoError && !body.contains("\"code\"")) {
            m_routing = false;
            emit logLine(QStringLiteral("Map: no answer from the route server: ") + reply->errorString());
            if (m_follower.active())
                return; // keep the old route; the next fix tries again
            setMessage(tr("No connection. Trying again…"));
            QTimer::singleShot(int(kRerouteMs), this, [this, id] {
                if (id == m_routeRequest && !m_follower.active() && !m_destination.isEmpty())
                    requestRoute();
            });
            return;
        }
        useRoute(body);
    });
}

void Navigator::useRoute(const QByteArray &osrm)
{
    m_routing = false;
    QString error;
    const Route route = Route::fromOsrm(osrm, &error);
    if (route.isEmpty()) {
        if (!m_follower.active())
            setMessage(error);
        return;
    }
    m_follower.start(route);
    if (m_demo) {
        m_demoAlong = 0;
        m_demoTimer->start();
        if (!m_map.hasFix())
            m_map.setFix(fromWorld(route.line.first()), 5, 0, 0);
    } else {
        m_follower.update(m_pos, m_accuracy, m_speed > 2 ? m_course : -1);
    }
    m_map.routeChanged();
    m_message.clear();
    emit logLine(QStringLiteral("Map: route of %1 km, %2 min, %3 turns").arg(route.metres() / 1000, 0, 'f', 1)
                     .arg(qRound(route.seconds / 60)).arg(route.steps.size()));
    prefetchAlong();
    emit changed();
}

void Navigator::prefetchAlong()
{
    const Route &r = m_follower.route();
    QSet<TileKey> seen;
    QVector<TileKey> keys;
    const int n = 1 << TileStore::kMaxZoom;
    for (double m = 0; m < r.metres() && keys.size() < kPrefetchTiles; m += 400) {
        const QPointF at = r.at(m) * n;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                // Only the neighbours that would show: within a third of a tile.
                TileKey k;
                k.z = TileStore::kMaxZoom;
                k.x = int(std::floor(at.x() + dx * 0.34));
                k.y = int(std::floor(at.y() + dy * 0.34));
                if (!seen.contains(k)) {
                    seen.insert(k);
                    keys.append(k);
                }
            }
        }
    }
    m_tiles.prefetch(keys);
}

void Navigator::stop()
{
    ++m_routeRequest; // forget an answer still on its way
    m_wantRoute = m_routing = false;
    m_destination.clear();
    m_demoTimer->stop();
    m_follower.clear();
    m_message.clear();
    m_map.routeChanged();
    emit changed();
}

// ---- places ----

void Navigator::search(const QString &text)
{
    const int id = ++m_searchRequest;
    m_searchMessage.clear();
    if (text.trimmed().size() < 2 || !m_net) {
        m_searching = false;
        m_results.clear();
        emit resultsChanged();
        return;
    }
    m_searching = true;
    emit resultsChanged();
    QUrl url(QString::fromLatin1(kGeocoder));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(text.trimmed())));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("12"));
    q.addQueryItem(QStringLiteral("lang"), QStringLiteral("en"));
    if (m_pos.valid()) { // nearer ones first; no need to say exactly where we are
        q.addQueryItem(QStringLiteral("lat"), QString::number(m_pos.lat, 'f', 2));
        q.addQueryItem(QStringLiteral("lon"), QString::number(m_pos.lon, 'f', 2));
    }
    url.setQuery(q);
    QNetworkReply *reply = m_net->get(request(url));
    QTimer::singleShot(15000, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        if (id != m_searchRequest)
            return;
        m_searching = false;
        m_results.clear();
        if (reply->error() == QNetworkReply::NoError) {
            m_results = parsePhoton(reply->readAll());
            for (QVariant &v : m_results) {
                QVariantMap place = v.toMap();
                if (m_pos.valid())
                    place.insert(QStringLiteral("distance"), distanceText(distanceMetres(m_pos, placeAt(place)), usesMiles()));
                v = place;
            }
            if (m_results.isEmpty())
                m_searchMessage = tr("Nothing found");
        } else {
            m_searchMessage = tr("Search failed: %1").arg(reply->errorString());
        }
        emit resultsChanged();
    });
}

QVariantList Navigator::parsePhoton(const QByteArray &json)
{
    QVariantList out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QStringLiteral("features")).toArray()) {
        const QJsonObject p = v.toObject().value(QStringLiteral("properties")).toObject();
        const QJsonArray at = v.toObject().value(QStringLiteral("geometry")).toObject().value(QStringLiteral("coordinates")).toArray();
        const auto text = [&](const char *key) { return p.value(QLatin1String(key)).toString(); };
        const QString address = (text("housenumber") + QLatin1Char(' ') + text("street")).trimmed();
        QString name = text("name");
        QStringList detail;
        if (name.isEmpty())
            name = address;
        else if (!address.isEmpty())
            detail.append(address);
        for (const char *key : {"city", "state", "country"})
            if (!text(key).isEmpty() && text(key) != name && !detail.contains(text(key)))
                detail.append(text(key));
        if (name.isEmpty() || at.size() < 2)
            continue;
        out.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("detail"), detail.join(QStringLiteral(", "))},
                               {QStringLiteral("lat"), at.at(1).toDouble()}, {QStringLiteral("lon"), at.at(0).toDouble()}});
    }
    return out;
}

QVariantList Navigator::places() const
{
    QVariantList out;
    for (const char *kind : {"home", "work"}) {
        const QVariantMap p = m_settings->value(QStringLiteral("map/") + QLatin1String(kind)).toMap();
        if (!p.isEmpty())
            out.append(p);
    }
    out += m_settings->value(QStringLiteral("map/recent")).toList();
    return out;
}

void Navigator::save(const QString &kind, const QVariantMap &place)
{
    if (kind != QLatin1String("home") && kind != QLatin1String("work"))
        return;
    QVariantMap p = place;
    p.insert(QStringLiteral("kind"), kind);
    m_settings->setValue(QStringLiteral("map/") + kind, p);
    emit placesChanged();
}

void Navigator::forget(const QVariantMap &place)
{
    const QString kind = place.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("home") || kind == QLatin1String("work")) {
        m_settings->remove(QStringLiteral("map/") + kind);
    } else {
        QVariantList recent = m_settings->value(QStringLiteral("map/recent")).toList();
        for (int i = recent.size() - 1; i >= 0; --i)
            if (samePlace(recent[i].toMap(), place))
                recent.removeAt(i);
        m_settings->setValue(QStringLiteral("map/recent"), recent);
    }
    emit placesChanged();
}
