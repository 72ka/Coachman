// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Draws the ground of the map, north up and without names, from vector tiles.
// The colours are those of Vela Maps at night (GPL-3.0).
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

namespace MapColors {
const QColor land(0x16, 0x26, 0x40), water(0x00, 0x0d, 0x2a), green(0x0d, 0x38, 0x47), pitch(0x0d, 0x49, 0x56),
    minor(0x3d, 0x5a, 0x77), service(0x2a, 0x40, 0x56), major(0x47, 0x67, 0x89), building(0x1c, 0x3b, 0x69),
    buildingLine(0x2e, 0x3d, 0x6d), commercial(0x1c, 0x26, 0x38), label(0xc3, 0xca, 0xd6), halo(0x1a, 0x22, 0x30),
    route(0x1f, 0x6f, 0xeb), routeEdge(0x12, 0x3f, 0x8c);
}

// The tiles that cover a square of that many pixels around center.
QVector<TileKey> tilesFor(const QPointF &center, double scale, int pixels, double zoom);

// zoom says how much to show and how wide roads are, at detail pixels per normal pixel.
void paintGround(Ground *ground, const QHash<TileKey, TilePtr> &tiles, double zoom, double detail);
