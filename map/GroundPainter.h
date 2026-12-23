// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Draws the ground of the map, north up and without names, from vector tiles.
// At night the colours are those of Vela Maps (GPL-3.0).
#pragma once

#include "TileStore.h"

#include <QImage>

struct Ground
{
    QImage image;
    QPointF center;    // in map coordinates
    double scale = 0;  // pixels for the whole map's side
    int missing = 0;   // tiles that were not there yet
    bool isNull() const { return image.isNull(); }
};

struct MapColors
{
    QColor land, water, green, pitch, path, rail, service, minor, major, trunk, motorway, edge, building, buildingLine,
        commercial, label, halo, route, routeEdge, other, otherEdge; // other: a route not chosen
    static const MapColors &night();
    static const MapColors &day();
};

// The tiles that cover a square of that many pixels around center.
QVector<TileKey> tilesFor(const QPointF &center, double scale, int pixels, double zoom);

// zoom says how much to show and how wide roads are, at detail pixels per normal pixel.
void paintGround(Ground *ground, const QHash<TileKey, TilePtr> &tiles, double zoom, double detail,
                 const MapColors &colors);
