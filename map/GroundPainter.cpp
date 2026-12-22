// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "GroundPainter.h"

#include <QPainter>

#include <cmath>

namespace {

struct RoadStyle
{
    VectorTile::Road road;
    double from;           // zoom
    double at12, at15, at18; // width in pixels
    QColor color;
};

// In drawing order.
const RoadStyle kRoads[] = {
    {VectorTile::Path, 16, 0, 0.6, 2.5, MapColors::service},
    {VectorTile::Rail, 13, 0.5, 1, 2.5, QColor(0x2e, 0x3d, 0x57)},
    {VectorTile::Service, 14.5, 0, 1.8, 10, MapColors::service},
    {VectorTile::Minor, 12.5, 0.6, 4, 26, MapColors::minor},
    {VectorTile::Tertiary, 11, 1.2, 6, 32, MapColors::minor},
    {VectorTile::Secondary, 9.5, 1.8, 7.5, 36, MapColors::major},
    {VectorTile::Primary, 8, 2.4, 9, 40, MapColors::major},
    {VectorTile::Trunk, 6, 3, 10, 44, QColor(0x50, 0x74, 0x9a)},
    {VectorTile::Motorway, 4, 3.4, 11, 46, QColor(0x5b, 0x82, 0xac)},
};

double widthAt(const RoadStyle &s, double zoom)
{
    if (zoom <= 12)
        return s.at12 * std::pow(2, (zoom - 12) * 0.4);
    const double a = zoom < 15 ? qMax(0.3, s.at12) : s.at15, b = zoom < 15 ? s.at15 : s.at18;
    return a * std::pow(b / a, (zoom < 15 ? zoom - 12 : zoom - 15) / 3);
}

} // namespace

QVector<TileKey> tilesFor(const QPointF &center, double scale, int pixels, double zoom)
{
    TileKey k;
    k.z = qBound(0, int(std::floor(zoom)), TileStore::kMaxZoom);
    const int n = 1 << k.z;
    const double half = pixels / 2.0 / scale;
    QVector<TileKey> out;
    for (k.y = qMax(0, int((center.y() - half) * n)); k.y <= qMin(n - 1, int((center.y() + half) * n)); ++k.y)
        for (k.x = qMax(0, int((center.x() - half) * n)); k.x <= qMin(n - 1, int((center.x() + half) * n)); ++k.x)
            out.append(k);
    return out;
}

void paintGround(Ground *g, const QHash<TileKey, TilePtr> &tiles, double zoom, double detail)
{
    QPainter p(&g->image);
    p.fillRect(g->image.rect(), MapColors::land);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF middle(g->image.width() / 2.0, g->image.height() / 2.0);
    const auto place = [&](const TileKey &k) { // from the tile's 0..1 to pixels
        const double side = g->scale / (1 << k.z);
        const QPointF corner = middle + (QPointF(double(k.x) / (1 << k.z), double(k.y) / (1 << k.z)) - g->center) * g->scale;
        return QTransform(side, 0, 0, side, corner.x(), corner.y());
    };
    const auto pen = [&](const QColor &c, double width) {
        QPen q(c, width * detail);
        q.setCosmetic(true); // widths are pixels, whatever the transform
        q.setCapStyle(Qt::RoundCap);
        q.setJoinStyle(Qt::RoundJoin);
        return q;
    };

    const struct { VectorTile::Fill fill; QColor color; double from; } fills[] = {
        {VectorTile::Commercial, MapColors::commercial, 12}, {VectorTile::Green, MapColors::green, 0},
        {VectorTile::Pitch, MapColors::pitch, 14}, {VectorTile::Water, MapColors::water, 0},
        {VectorTile::Building, MapColors::building, 15.2},
    };
    for (const auto &f : fills) {
        if (zoom < f.from)
            continue;
        const bool building = f.fill == VectorTile::Building;
        p.setPen(building && detail >= 1 ? pen(MapColors::buildingLine, 1) : QPen(Qt::NoPen));
        p.setBrush(f.color);
        // Buildings are many and small: soft edges cost a lot and hardly show.
        p.setRenderHint(QPainter::Antialiasing, !building);
        for (auto t = tiles.constBegin(); t != tiles.constEnd(); ++t) {
            p.setTransform(place(t.key()));
            p.drawPath(t.value()->fills[f.fill]);
        }
        p.setRenderHint(QPainter::Antialiasing);
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(pen(MapColors::water, zoom < 13 ? 1.2 : 3));
    for (auto t = tiles.constBegin(); t != tiles.constEnd(); ++t) {
        p.setTransform(place(t.key()));
        for (const QPolygonF &r : t.value()->rivers)
            p.drawPolyline(r);
    }

    // All edges first, so that crossings look joined.
    for (int pass = 0; pass < 2; ++pass) {
        for (const RoadStyle &s : kRoads) {
            if (zoom < s.from)
                continue;
            const double width = widthAt(s, zoom);
            if (pass == 0 && (width < 4 || s.road < VectorTile::Service))
                continue;
            for (auto t = tiles.constBegin(); t != tiles.constEnd(); ++t) {
                p.setTransform(place(t.key()));
                for (const VectorTile::Line &l : t.value()->roads[s.road]) {
                    const double w = l.ramp ? width * 0.6 : width;
                    QColor c = pass == 0 ? MapColors::land : s.color;
                    if (l.tunnel) {
                        if (pass == 0)
                            continue;
                        c.setAlpha(90);
                    }
                    p.setPen(pen(c, pass == 0 ? w + 2.5 : w));
                    p.drawPolyline(l.points);
                }
            }
        }
    }
}
