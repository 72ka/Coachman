// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A route from an OSRM server, and following one: how far along we are, what the
// next turn is, and whether we have left it.
#pragma once

#include "Geo.h"

#include <QByteArray>
#include <QString>
#include <QVector>

struct RouteStep
{
    enum class Turn {
        Depart, Straight, SlightLeft, Left, SharpLeft, SlightRight, Right, SharpRight, UTurn,
        Merge, RampLeft, RampRight, KeepLeft, KeepRight, Roundabout, Arrive
    };
    Turn turn = Turn::Straight;
    int exit = 0;     // of a roundabout
    QString road;     // to follow after the turn
    QString text;     // "Turn left onto Main Street"
    double start = 0; // metres from the start of the route
};

struct Route
{
    QVector<QPointF> line;  // in map coordinates
    QVector<double> along;  // metres from the start, for each point
    QVector<RouteStep> steps;
    double seconds = 0;

    bool isEmpty() const { return line.size() < 2; }
    double metres() const { return along.isEmpty() ? 0 : along.last(); }
    QPointF at(double metres, double *bearingDeg = nullptr) const;
    int segmentAt(double metres) const;

    static Route fromOsrm(const QByteArray &json, QString *error);
};

class RouteFollower
{
public:
    void start(const Route &route);
    void clear() { m_route = Route(); }
    bool active() const { return !m_route.isEmpty(); }
    const Route &route() const { return m_route; }

    // courseDeg: -1 if unknown.
    void update(const LatLon &pos, double accuracyMetres, double courseDeg);

    double along() const { return m_along; }
    bool onRoute() const { return m_onRoute; }
    bool offRoute() const { return m_misses >= 3; } // for long enough to want a new one
    bool arrived() const { return active() && m_route.metres() - m_along < 25; }

    const RouteStep *next(int skip = 0) const; // the coming turn; skip: how many after it
    double metresToNext() const;
    double metresLeft() const { return qMax(0.0, m_route.metres() - m_along); }
    double secondsLeft() const;

private:
    Route m_route;
    double m_along = 0;
    bool m_onRoute = true;
    int m_misses = 0;
};
