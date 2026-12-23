// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Places on the earth and on the map. The map is Web Mercator, as a square with
// sides of 1: x grows to the east, y to the south.
#pragma once

#include <QPointF>
#include <QtMath>

#include <cmath>

struct LatLon
{
    double lat = 0, lon = 0;
    bool valid() const { return lat != 0 || lon != 0; }
};

inline double radians(double deg) { return deg * M_PI / 180; }

inline QPointF toWorld(const LatLon &p)
{
    const double lat = radians(qBound(-85.0, p.lat, 85.0));
    return QPointF((p.lon + 180) / 360, (1 - std::log(std::tan(lat) + 1 / std::cos(lat)) / M_PI) / 2);
}

inline LatLon fromWorld(const QPointF &w)
{
    LatLon p;
    p.lon = w.x() * 360 - 180;
    p.lat = std::atan(std::sinh(M_PI * (1 - 2 * w.y()))) * 180 / M_PI;
    return p;
}

// The length of the whole map's side there, in metres.
inline double worldMetres(double lat) { return 40075016.686 * std::cos(radians(lat)); }

inline double distanceMetres(const LatLon &a, const LatLon &b)
{
    const double dLat = std::sin(radians(b.lat - a.lat) / 2), dLon = std::sin(radians(b.lon - a.lon) / 2);
    const double h = dLat * dLat + std::cos(radians(a.lat)) * std::cos(radians(b.lat)) * dLon * dLon;
    return 12742017.6 * std::asin(std::sqrt(qMin(1.0, h)));
}

// Degrees clockwise from north.
inline double bearing(const QPointF &worldA, const QPointF &worldB)
{
    const QPointF d = worldB - worldA;
    const double b = std::atan2(d.x(), -d.y()) * 180 / M_PI;
    return b < 0 ? b + 360 : b;
}

// How high the sun stands, in degrees; good to a degree or so.
inline double sunElevation(const LatLon &p, double unixSeconds)
{
    const double d = unixSeconds / 86400 - 10957.5; // days since noon, 1 January 2000
    const double g = radians(357.529 + 0.98560028 * d);
    const double l = radians(280.459 + 0.98564736 * d + 1.915 * std::sin(g) + 0.020 * std::sin(2 * g));
    const double e = radians(23.439);
    const double ra = std::atan2(std::cos(e) * std::sin(l), std::cos(l)), dec = std::asin(std::sin(e) * std::sin(l));
    const double hour = radians(280.4606 + 360.9856474 * d + p.lon) - ra;
    return std::asin(std::sin(radians(p.lat)) * std::sin(dec)
                     + std::cos(radians(p.lat)) * std::cos(dec) * std::cos(hour)) * 180 / M_PI;
}

// The shortest turn from a to b, -180..180.
inline double turnAngle(double a, double b)
{
    return std::fmod(std::fmod(b - a, 360) + 540, 360) - 180;
}
