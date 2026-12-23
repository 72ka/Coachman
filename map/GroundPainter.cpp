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
    QColor MapColors::*color;
};

// In drawing order.
const RoadStyle kRoads[] = {
    {VectorTile::Path, 16, 0, 0.6, 2.5, &MapColors::path},
    {VectorTile::Rail, 13, 0.5, 1, 2.5, &MapColors::rail},
    {VectorTile::Service, 14.5, 0, 1.8, 10, &MapColors::service},
    {VectorTile::Minor, 12.5, 0.6, 4, 26, &MapColors::minor},
    {VectorTile::Tertiary, 11, 1.2, 6, 32, &MapColors::minor},
    {VectorTile::Secondary, 9.5, 1.8, 7.5, 36, &MapColors::major},
    {VectorTile::Primary, 8, 2.4, 9, 40, &MapColors::major},
    {VectorTile::Trunk, 6, 3, 10, 44, &MapColors::trunk},
    {VectorTile::Motorway, 4, 3.4, 11, 46, &MapColors::motorway},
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

const MapColors &MapColors::night()
{
    static const MapColors c = [] {
        MapColors m;
        m.land = m.edge = QColor(0x16, 0x26, 0x40);
        m.water = QColor(0x00, 0x0d, 0x2a);
        m.green = QColor(0x0d, 0x38, 0x47);
        m.pitch = QColor(0x0d, 0x49, 0x56);
        m.path = m.service = QColor(0x2a, 0x40, 0x56);
        m.rail = QColor(0x2e, 0x3d, 0x57);
        m.minor = QColor(0x3d, 0x5a, 0x77);
        m.major = QColor(0x47, 0x67, 0x89);
        m.trunk = QColor(0x50, 0x74, 0x9a);
        m.motorway = QColor(0x5b, 0x82, 0xac);
        m.building = QColor(0x1c, 0x3b, 0x69);
        m.buildingLine = QColor(0x2e, 0x3d, 0x6d);
        m.commercial = QColor(0x1c, 0x26, 0x38);
        m.label = QColor(0xc3, 0xca, 0xd6);
        m.halo = QColor(0x1a, 0x22, 0x30);
        m.route = QColor(0x1f, 0x6f, 0xeb);
        m.routeEdge = QColor(0x12, 0x3f, 0x8c);
        m.other = QColor(0x7d, 0x8f, 0xad);
        m.otherEdge = QColor(0x3c, 0x4a, 0x63);
        return m;
    }();
    return c;
}

const MapColors &MapColors::day()
{
    static const MapColors c = [] {
        MapColors m;
        m.land = QColor(0xf1, 0xf2, 0xee);
        m.edge = QColor(0xc6, 0xca, 0xce);
        m.water = QColor(0x9c, 0xd0, 0xe8);
        m.green = QColor(0xc6, 0xe6, 0xc3);
        m.pitch = QColor(0xad, 0xdb, 0xb1);
        m.path = QColor(0xd8, 0xd9, 0xd4);
        m.rail = QColor(0xc9, 0xcc, 0xd0);
        m.service = m.minor = m.major = QColor(0xff, 0xff, 0xff);
        m.trunk = QColor(0xfd, 0xe6, 0xa0);
        m.motorway = QColor(0xf9, 0xd0, 0x6c);
        m.building = QColor(0xe1, 0xe2, 0xdf);
        m.buildingLine = QColor(0xcf, 0xd1, 0xce);
        m.commercial = QColor(0xea, 0xe9, 0xe1);
        m.label = QColor(0x33, 0x3b, 0x47);
        m.halo = QColor(0xff, 0xff, 0xff);
        m.route = QColor(0x1a, 0x6c, 0xf0);
        m.routeEdge = QColor(0x0d, 0x47, 0xa8);
        m.other = QColor(0x9d, 0xb4, 0xd6);
        m.otherEdge = QColor(0x6f, 0x88, 0xb0);
        return m;
    }();
    return c;
}

void paintGround(Ground *g, const QHash<TileKey, TilePtr> &tiles, double zoom, double detail,
                 const MapColors &colors)
{
    QPainter p(&g->image);
    p.fillRect(g->image.rect(), colors.land);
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
        {VectorTile::Commercial, colors.commercial, 12}, {VectorTile::Green, colors.green, 0},
        {VectorTile::Pitch, colors.pitch, 14}, {VectorTile::Water, colors.water, 0},
        {VectorTile::Building, colors.building, 15.2},
    };
    for (const auto &f : fills) {
        if (zoom < f.from)
            continue;
        const bool building = f.fill == VectorTile::Building;
        p.setPen(building && detail >= 1 ? pen(colors.buildingLine, 1) : QPen(Qt::NoPen));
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
    p.setPen(pen(colors.water, zoom < 13 ? 1.2 : 3));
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
            if (pass == 0 && (width < (colors.edge == colors.land ? 4 : 1.2) || s.road < VectorTile::Service))
                continue;
            for (auto t = tiles.constBegin(); t != tiles.constEnd(); ++t) {
                p.setTransform(place(t.key()));
                for (const VectorTile::Line &l : t.value()->roads[s.road]) {
                    const double w = l.ramp ? width * 0.6 : width;
                    QColor c = pass == 0 ? colors.edge : colors.*s.color;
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
