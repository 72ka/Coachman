// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "VectorTile.h"

#include "coachman/Protobuf.h"

#include <QHash>
#include <QVariant>

#include <cmath>
#include <cstring>

using coachman::PbField;
using coachman::PbReader;
using coachman::WireType;

namespace {

struct Feature
{
    int type = 0; // 1 point, 2 line, 3 polygon
    QVector<quint32> tags;
    const uint8_t *geometry = nullptr;
    size_t geometrySize = 0;
};

struct Layer
{
    QString name;
    double extent = 4096;
    QVector<QString> keys;
    QVector<QVariant> values;
    QVector<Feature> features;

    QVariant get(const Feature &f, const char *key) const
    {
        for (int i = 0; i + 1 < f.tags.size(); i += 2)
            if (int(f.tags[i]) < keys.size() && int(f.tags[i + 1]) < values.size()
                && keys[int(f.tags[i])] == QLatin1String(key))
                return values[int(f.tags[i + 1])];
        return QVariant();
    }
    QString text(const Feature &f, const char *key) const { return get(f, key).toString(); }
};

class Varints
{
public:
    Varints(const uint8_t *p, size_t n) : m_p(p), m_end(p + n) {}
    bool next(quint32 *v)
    {
        quint64 r = 0;
        for (int shift = 0; m_p < m_end && shift < 64; shift += 7) {
            const uint8_t b = *m_p++;
            r |= quint64(b & 127) << shift;
            if (b < 128) {
                *v = quint32(r);
                return true;
            }
        }
        return false;
    }

private:
    const uint8_t *m_p, *m_end;
};

QVariant readValue(const PbField &f)
{
    PbReader r(f.data, f.size);
    PbField v;
    while (r.next(v)) {
        switch (v.number) {
        case 1: return QString::fromUtf8(reinterpret_cast<const char *>(v.data), int(v.size));
        case 2: {
            float x;
            const quint32 bits = quint32(v.varint);
            std::memcpy(&x, &bits, 4);
            return double(x);
        }
        case 3: {
            double x;
            const quint64 bits = v.varint;
            std::memcpy(&x, &bits, 8);
            return x;
        }
        case 6: return qlonglong(v.varint >> 1) ^ -qlonglong(v.varint & 1);
        case 7: return v.varint != 0;
        default: return qlonglong(v.varint);
        }
    }
    return QVariant();
}

Layer readLayer(const PbField &field)
{
    Layer l;
    PbReader r(field.data, field.size);
    PbField f;
    while (r.next(f)) {
        if (f.number == 1) {
            l.name = QString::fromUtf8(reinterpret_cast<const char *>(f.data), int(f.size));
        } else if (f.number == 2 && f.type == WireType::LengthDelimited) {
            Feature feature;
            PbReader fr(f.data, f.size);
            PbField g;
            while (fr.next(g)) {
                if (g.number == 2 && g.type == WireType::LengthDelimited) {
                    Varints v(g.data, g.size);
                    quint32 t;
                    while (v.next(&t))
                        feature.tags.append(t);
                } else if (g.number == 3) {
                    feature.type = int(g.varint);
                } else if (g.number == 4 && g.type == WireType::LengthDelimited) {
                    feature.geometry = g.data;
                    feature.geometrySize = g.size;
                }
            }
            l.features.append(feature);
        } else if (f.number == 3) {
            l.keys.append(QString::fromUtf8(reinterpret_cast<const char *>(f.data), int(f.size)));
        } else if (f.number == 4 && f.type == WireType::LengthDelimited) {
            l.values.append(readValue(f));
        } else if (f.number == 5 && f.varint > 0) {
            l.extent = double(f.varint);
        }
    }
    return l;
}

QVector<QPolygonF> geometry(const Feature &f, double extent)
{
    QVector<QPolygonF> out;
    Varints v(f.geometry, f.geometrySize);
    qint64 x = 0, y = 0;
    quint32 command;
    while (v.next(&command)) {
        const int op = int(command & 7);
        quint32 count = command >> 3;
        if (op == 7) { // close
            if (!out.isEmpty() && !out.last().isEmpty())
                out.last().append(out.last().first());
            continue;
        }
        if (op != 1 && op != 2)
            break;
        while (count--) {
            quint32 dx, dy;
            if (!v.next(&dx) || !v.next(&dy))
                return out;
            x += qint32(dx >> 1) ^ -qint32(dx & 1);
            y += qint32(dy >> 1) ^ -qint32(dy & 1);
            if (op == 1)
                out.append(QPolygonF());
            if (out.isEmpty())
                return out;
            out.last().append(QPointF(double(x) / extent, double(y) / extent));
        }
    }
    return out;
}

QString nameOf(const Layer &l, const Feature &f)
{
    QString n = l.text(f, "name:latin");
    if (n.isEmpty())
        n = l.text(f, "name_en");
    return n.isEmpty() ? l.text(f, "name") : n;
}

int roadClass(const QString &c)
{
    static const QHash<QString, int> classes = {
        {QStringLiteral("motorway"), VectorTile::Motorway}, {QStringLiteral("trunk"), VectorTile::Trunk},
        {QStringLiteral("primary"), VectorTile::Primary}, {QStringLiteral("secondary"), VectorTile::Secondary},
        {QStringLiteral("tertiary"), VectorTile::Tertiary}, {QStringLiteral("minor"), VectorTile::Minor},
        {QStringLiteral("busway"), VectorTile::Service}, {QStringLiteral("service"), VectorTile::Service},
        {QStringLiteral("track"), VectorTile::Service}, {QStringLiteral("rail"), VectorTile::Rail},
        {QStringLiteral("path"), VectorTile::Path},
    };
    return classes.value(c, -1);
}

int fillClass(const QString &layer, const QString &c, const QString &subclass)
{
    if (layer == QLatin1String("water"))
        return VectorTile::Water;
    if (layer == QLatin1String("building"))
        return VectorTile::Building;
    if (layer == QLatin1String("park"))
        return VectorTile::Green;
    if (layer == QLatin1String("landcover"))
        return c == QLatin1String("grass") || c == QLatin1String("wood") || c == QLatin1String("wetland")
                       || subclass == QLatin1String("park")
                   ? VectorTile::Green
                   : -1;
    if (layer == QLatin1String("aeroway"))
        return VectorTile::Commercial;
    if (layer == QLatin1String("landuse")) {
        if (c == QLatin1String("pitch") || c == QLatin1String("track") || c == QLatin1String("playground"))
            return VectorTile::Pitch;
        if (c == QLatin1String("cemetery"))
            return VectorTile::Green;
        if (c == QLatin1String("commercial") || c == QLatin1String("retail") || c == QLatin1String("industrial")
            || c == QLatin1String("railway") || c == QLatin1String("hospital") || c == QLatin1String("school")
            || c == QLatin1String("university"))
            return VectorTile::Commercial;
    }
    return -1;
}

void addRoadName(const Layer &l, const Feature &f, VectorTile *out)
{
    VectorTile::RoadName n;
    n.rank = roadClass(l.text(f, "class"));
    n.text = nameOf(l, f);
    n.ref = l.text(f, "ref").section(QLatin1Char(';'), 0, 0);
    if (n.rank < VectorTile::Minor || (n.text.isEmpty() && n.ref.isEmpty()))
        return;
    // The longest stretch that keeps close to one direction carries the name.
    double best = 0;
    for (const QPolygonF &line : geometry(f, l.extent)) {
        for (int i = 0; i + 1 < line.size(); ++i) {
            const QPointF first = line[i + 1] - line[i];
            int j = i + 1;
            for (; j + 1 < line.size(); ++j) {
                const QPointF d = line[j + 1] - line[j];
                const double cross = first.x() * d.y() - first.y() * d.x();
                if (QPointF::dotProduct(first, d) <= 0
                    || std::abs(cross) > 0.2 * std::hypot(first.x(), first.y()) * std::hypot(d.x(), d.y()))
                    break;
            }
            const QPointF whole = line[j] - line[i];
            const double length = std::hypot(whole.x(), whole.y());
            const QPointF middle = line[i] + whole / 2;
            if (length > best && middle.x() >= 0 && middle.x() < 1 && middle.y() >= 0 && middle.y() < 1) {
                best = length;
                n.at = middle;
                n.along = whole;
            }
        }
    }
    if (best > 0)
        out->names.append(n);
}

} // namespace

bool VectorTile::decode(const QByteArray &data, VectorTile *out)
{
    PbReader r(reinterpret_cast<const uint8_t *>(data.constData()), size_t(data.size()));
    PbField field;
    while (r.next(field)) {
        if (field.number != 3 || field.type != WireType::LengthDelimited)
            continue;
        const Layer l = readLayer(field);
        for (const Feature &f : l.features) {
            const QString c = l.text(f, "class");
            if (l.name == QLatin1String("transportation") && f.type == 2) {
                const int road = roadClass(c);
                if (road < 0)
                    continue;
                for (const QPolygonF &points : geometry(f, l.extent)) {
                    Line line;
                    line.points = points;
                    line.ramp = l.get(f, "ramp").toInt() == 1;
                    line.tunnel = l.text(f, "brunnel") == QLatin1String("tunnel");
                    out->roads[road].append(line);
                }
            } else if (l.name == QLatin1String("transportation_name") && f.type == 2) {
                addRoadName(l, f, out);
            } else if (l.name == QLatin1String("waterway") && f.type == 2) {
                out->rivers += geometry(f, l.extent);
            } else if (l.name == QLatin1String("place") && f.type == 1) {
                static const QStringList order = {
                    QStringLiteral("city"), QStringLiteral("town"), QStringLiteral("village"),
                    QStringLiteral("suburb"), QStringLiteral("quarter"), QStringLiteral("neighbourhood"),
                    QStringLiteral("hamlet")};
                const int kind = order.indexOf(c);
                const QVector<QPolygonF> at = geometry(f, l.extent);
                if (kind < 0 || at.isEmpty() || at.first().isEmpty())
                    continue;
                Place p;
                p.text = nameOf(l, f);
                p.at = at.first().first();
                p.rank = kind * 100 + l.get(f, "rank").toInt();
                if (!p.text.isEmpty())
                    out->places.append(p);
            } else if (f.type == 3) {
                const int fill = fillClass(l.name, c, l.text(f, "subclass"));
                if (fill < 0)
                    continue;
                for (const QPolygonF &ring : geometry(f, l.extent))
                    out->fills[fill].addPolygon(ring);
            }
        }
    }
    return !r.error();
}

QVector<VectorTile::Poi> VectorTile::pois(const QByteArray &data)
{
    QVector<Poi> out;
    PbReader r(reinterpret_cast<const uint8_t *>(data.constData()), size_t(data.size()));
    PbField field;
    while (r.next(field)) {
        if (field.number != 3 || field.type != WireType::LengthDelimited)
            continue;
        const Layer l = readLayer(field);
        if (l.name != QLatin1String("poi"))
            continue;
        for (const Feature &f : l.features) {
            const QVector<QPolygonF> at = geometry(f, l.extent);
            if (f.type != 1 || at.isEmpty() || at.first().isEmpty())
                continue;
            Poi p;
            p.text = nameOf(l, f);
            p.kind = l.text(f, "class") + QLatin1Char(' ') + l.text(f, "subclass");
            p.at = at.first().first();
            out.append(p);
        }
    }
    return out;
}
