// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Route.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <limits>

namespace {

using Turn = RouteStep::Turn;

QVector<LatLon> decodePolyline(const QString &text, double precision)
{
    QVector<LatLon> out;
    const QByteArray s = text.toLatin1();
    int i = 0;
    qint64 v[2] = {0, 0};
    while (i < s.size()) {
        for (qint64 &value : v) {
            qint64 bits = 0;
            int shift = 0, b = 0;
            do {
                if (i >= s.size() || shift > 40)
                    return out;
                b = s.at(i++) - 63;
                bits |= qint64(b & 31) << shift;
                shift += 5;
            } while (b >= 32);
            value += bits & 1 ? ~(bits >> 1) : bits >> 1;
        }
        LatLon p;
        p.lat = double(v[0]) / precision;
        p.lon = double(v[1]) / precision;
        out.append(p);
    }
    return out;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("Route", text);
}

Turn turnOf(const QString &type, const QString &modifier)
{
    const bool left = modifier.contains(QLatin1String("left"));
    if (type == QLatin1String("depart"))
        return Turn::Depart;
    if (type == QLatin1String("arrive"))
        return Turn::Arrive;
    if (type.startsWith(QLatin1String("roundabout")) || type.startsWith(QLatin1String("rotary"))
        || type.startsWith(QLatin1String("exit r")))
        return Turn::Roundabout;
    if (type == QLatin1String("merge"))
        return Turn::Merge;
    if (type == QLatin1String("on ramp") || type == QLatin1String("off ramp"))
        return left ? Turn::RampLeft : Turn::RampRight;
    if (type == QLatin1String("fork") && modifier != QLatin1String("straight"))
        return left ? Turn::KeepLeft : Turn::KeepRight;
    if (modifier == QLatin1String("uturn"))
        return Turn::UTurn;
    if (modifier.startsWith(QLatin1String("slight")))
        return left ? Turn::SlightLeft : Turn::SlightRight;
    if (modifier.startsWith(QLatin1String("sharp")))
        return left ? Turn::SharpLeft : Turn::SharpRight;
    if (left)
        return Turn::Left;
    return modifier == QLatin1String("right") ? Turn::Right : Turn::Straight;
}

QString describe(const RouteStep &s, const QString &towards)
{
    QString text;
    switch (s.turn) {
    case Turn::Depart: text = tr("Start"); break;
    case Turn::Straight: text = tr("Continue"); break;
    case Turn::SlightLeft: text = tr("Bear left"); break;
    case Turn::Left: text = tr("Turn left"); break;
    case Turn::SharpLeft: text = tr("Sharp left"); break;
    case Turn::SlightRight: text = tr("Bear right"); break;
    case Turn::Right: text = tr("Turn right"); break;
    case Turn::SharpRight: text = tr("Sharp right"); break;
    case Turn::UTurn: text = tr("Make a U-turn"); break;
    case Turn::Merge: text = tr("Merge"); break;
    case Turn::RampLeft: text = tr("Take the ramp on the left"); break;
    case Turn::RampRight: text = tr("Take the ramp on the right"); break;
    case Turn::KeepLeft: text = tr("Keep left"); break;
    case Turn::KeepRight: text = tr("Keep right"); break;
    case Turn::Roundabout:
        text = s.exit > 0 ? tr("At the roundabout, take exit %1").arg(s.exit) : tr("Enter the roundabout");
        break;
    case Turn::Arrive: return tr("Arrive at your destination");
    }
    if (!s.road.isEmpty())
        return tr("%1 onto %2").arg(text, s.road);
    return towards.isEmpty() ? text : tr("%1 towards %2").arg(text, towards);
}

} // namespace

Route Route::fromOsrm(const QByteArray &json, QString *error)
{
    Route r;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    const QJsonObject route = root.value(QStringLiteral("routes")).toArray().first().toObject();
    const QVector<LatLon> points = decodePolyline(route.value(QStringLiteral("geometry")).toString(), 1e6);
    if (points.size() < 2) {
        if (error) {
            const QString why = root.value(QStringLiteral("message")).toString();
            *error = why.isEmpty() ? tr("No route found") : why;
        }
        return r;
    }
    r.seconds = route.value(QStringLiteral("duration")).toDouble();
    double sum = 0;
    for (int i = 0; i < points.size(); ++i) {
        if (i)
            sum += distanceMetres(points[i - 1], points[i]);
        r.line.append(toWorld(points[i]));
        r.along.append(sum);
    }

    // The steps' own lengths add up to the server's total; ours may differ a little.
    const double total = route.value(QStringLiteral("distance")).toDouble();
    const double scale = total > 0 ? sum / total : 1;
    double at = 0;
    for (const QJsonValue &leg : route.value(QStringLiteral("legs")).toArray()) {
        for (const QJsonValue &v : leg.toObject().value(QStringLiteral("steps")).toArray()) {
            const QJsonObject o = v.toObject();
            const QJsonObject m = o.value(QStringLiteral("maneuver")).toObject();
            const QString type = m.value(QStringLiteral("type")).toString();
            RouteStep s;
            s.turn = turnOf(type, m.value(QStringLiteral("modifier")).toString());
            s.exit = m.value(QStringLiteral("exit")).toInt();
            s.start = at * scale;
            at += o.value(QStringLiteral("distance")).toDouble();
            s.road = o.value(QStringLiteral("name")).toString();
            const QString ref = o.value(QStringLiteral("ref")).toString().section(QLatin1Char(';'), 0, 0).trimmed();
            if (s.road.isEmpty())
                s.road = ref;
            // Not worth telling the driver: the road merely changes its name, or a roundabout ends.
            const bool quiet = type.startsWith(QLatin1String("exit r"))
                               || (s.turn == Turn::Straight
                                   && (type == QLatin1String("new name") || type == QLatin1String("turn")
                                       || type == QLatin1String("notification") || type == QLatin1String("continue")));
            if (quiet && !r.steps.isEmpty())
                continue;
            s.text = describe(s, o.value(QStringLiteral("destinations")).toString().section(QLatin1Char(','), 0, 0));
            r.steps.append(s);
        }
    }
    return r;
}

int Route::segmentAt(double metres) const
{
    const auto it = std::upper_bound(along.constBegin(), along.constEnd(), metres);
    return qBound(0, int(it - along.constBegin()) - 1, line.size() - 2);
}

QPointF Route::at(double metres, double *bearingDeg) const
{
    const int i = segmentAt(metres);
    const double len = along[i + 1] - along[i];
    const double t = len > 0 ? qBound(0.0, (metres - along[i]) / len, 1.0) : 0;
    if (bearingDeg)
        *bearingDeg = bearing(line[i], line[i + 1]);
    return line[i] + (line[i + 1] - line[i]) * t;
}

void RouteFollower::start(const Route &route)
{
    m_route = route;
    m_along = 0;
    m_onRoute = true;
    m_misses = 0;
}

void RouteFollower::update(const LatLon &pos, double accuracy, double course)
{
    if (!active())
        return;
    const QPointF p = toWorld(pos);
    const double metres = worldMetres(pos.lat);
    const double limit = qBound(35.0, accuracy * 1.5, 80.0);

    // Search near where we were first, so that a road crossing the route later does not catch us.
    double best = std::numeric_limits<double>::max(), bestAlong = m_along;
    for (int pass = 0; pass < 2 && best > limit; ++pass) {
        for (int i = 0; i + 1 < m_route.line.size(); ++i) {
            if (pass == 0 && (m_route.along[i + 1] < m_along - 150 || m_route.along[i] > m_along + 600))
                continue;
            const QPointF a = m_route.line[i], d = m_route.line[i + 1] - a;
            const double len2 = QPointF::dotProduct(d, d);
            const double t = len2 > 0 ? qBound(0.0, QPointF::dotProduct(p - a, d) / len2, 1.0) : 0;
            const QPointF off = p - (a + d * t);
            double dist = std::sqrt(QPointF::dotProduct(off, off)) * metres;
            if (course >= 0 && len2 > 0 && std::abs(turnAngle(course, bearing(a, a + d))) > 100)
                dist += 30; // the other carriageway, or the way back
            if (dist < best) {
                best = dist;
                bestAlong = m_route.along[i] + t * (m_route.along[i + 1] - m_route.along[i]);
            }
        }
    }
    m_onRoute = best <= limit;
    if (m_onRoute) {
        m_along = bestAlong;
        m_misses = 0;
    } else {
        ++m_misses;
    }
}

const RouteStep *RouteFollower::next(int skip) const
{
    for (const RouteStep &s : m_route.steps)
        if (s.turn != Turn::Depart && (s.start > m_along + 5 || s.turn == Turn::Arrive) && skip-- == 0)
            return &s;
    return nullptr;
}

double RouteFollower::metresToNext() const
{
    const RouteStep *s = next();
    return s ? qMax(0.0, s->start - m_along) : 0;
}

double RouteFollower::secondsLeft() const
{
    return m_route.metres() > 0 ? m_route.seconds * metresLeft() / m_route.metres() : 0;
}
