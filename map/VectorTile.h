// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A map tile in the Mapbox vector format with the OpenMapTiles layers, reduced to
// what Coachman draws. Coordinates run from 0 to 1 across the tile.
#pragma once

#include <QByteArray>
#include <QPainterPath>
#include <QPolygonF>
#include <QString>
#include <QVector>

struct VectorTile
{
    enum Fill { Land, Commercial, Green, Pitch, Water, Building, FillCount };
    enum Road { Path, Rail, Service, Minor, Tertiary, Secondary, Primary, Trunk, Motorway, RoadCount };

    struct Line
    {
        QPolygonF points;
        bool ramp = false;
        bool tunnel = false;
    };
    struct RoadName
    {
        QString text;
        QString ref;       // a road number, "A1"
        QPointF at, along; // the middle of a straight stretch, and its direction (length: the stretch's)
        int rank = 0;      // Road
    };
    struct Place
    {
        QString text;
        QPointF at;
        int rank = 0; // smaller is more important
    };

    QPainterPath fills[FillCount];
    QVector<QPolygonF> rivers;
    QVector<Line> roads[RoadCount];
    QVector<RoadName> names;
    QVector<Place> places;

    static bool decode(const QByteArray &data, VectorTile *out);
};
