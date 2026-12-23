// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The moving map. The ground is drawn now and then on another thread, larger than the
// screen; every frame turns and tilts it into place, which is cheap, and draws names,
// the route and our own position on top.
#pragma once

#include "GroundPainter.h"
#include "Route.h"

#include <QElapsedTimer>
#include <QObject>

class QPainter;

class MapView : public QObject
{
    Q_OBJECT
public:
    MapView(TileStore *tiles, const RouteFollower *follower, QObject *parent = nullptr);
    ~MapView();

    // courseDeg, speed: -1 if unknown. For a route in progress, call it after the follower's update().
    void setFix(const LatLon &pos, double accuracyMetres, double courseDeg, double metresPerSecond);
    void setStart(const LatLon &pos); // where to look before there is a fix
    void routeChanged();
    bool hasFix() const { return m_hasFix; }

    // area: where on the image; clear: the part of it that no panel covers.
    void paint(QImage *image, const QRectF &area, const QRectF &clear, double unit);

    void pan(const QPointF &pixels);
    void zoomBy(double steps);
    void recenter();
    bool following() const { return m_following && !m_overview; }
    void showOverview(); // the whole route, or all to choose from; recenter() ends it
    bool overview() const { return m_overview; }
    // Routes to choose from, drawn instead of the one we follow; none: back to that.
    void setChoices(const QVector<Route> &routes, int chosen);
    void setDay(bool day);
    bool moving() const; // worth painting again soon
    void advanceBy(double seconds) { m_testTime += seconds; } // for the tests: pretend time passed
    bool groundReady() const { return !m_near.isNull() && !m_near.missing && !m_busy; }

signals:
    void changed();

private:
    struct Camera
    {
        QPointF center;    // in map coordinates; shown at anchor
        QPointF anchor;    // in pixels
        double heading = 0; // degrees
        double scale = 1;  // pixels for the whole map's side, at the anchor
        double unit = 1;
        double c = 1, k = 0; // the tilt
        double sinH = 0, cosH = 1;

        // Returns the depth: 1 at the anchor, more is further away; under 0.3 is behind us.
        double project(const QPointF &world, QPointF *screen) const;
    };

    double now() const { return m_clock.elapsed() / 1000.0 + m_testTime; }
    void advance();
    double wantedZoom() const;
    void updateGround(const Camera &cam);
    void renderGround(double zoom, const QPointF &center);
    void warp(QImage *image, const QRect &area, const Camera &cam) const;
    void paintRoute(QPainter &p, const Camera &cam, const QRectF &area) const;
    void paintLine(QPainter &p, const Camera &cam, const QRectF &area, const Route &r, double from, bool chosen) const;
    void paintPin(QPainter &p, const Camera &cam, const QPointF &world, const QColor &color) const;
    const MapColors &colors() const { return m_day ? MapColors::day() : MapColors::night(); }
    void paintNames(QPainter &p, const Camera &cam, const QRectF &clear);
    void paintPuck(QPainter &p, const Camera &cam) const;
    QImage nameImage(const QString &text, int pixels, bool shield);

    TileStore *m_tiles;
    const RouteFollower *m_follower;
    QThreadPool m_pool;
    QElapsedTimer m_clock;
    double m_testTime = 0;

    // The last fix, and what is shown, which glides after it.
    bool m_hasFix = false;
    LatLon m_fix;
    double m_fixTime = 0, m_speed = 0, m_course = -1, m_accuracy = 0;
    double m_fixAlong = 0;
    double m_movedTime = -10; // when a fix last said that we move
    QPointF m_pos;
    double m_heading = 0;
    double m_along = 0;
    double m_lastFrame = -1;

    bool m_following = true;
    bool m_overview = false;
    QVector<Route> m_choices;
    int m_chosen = 0;
    bool m_day = false;
    bool m_recolor = false;
    double m_pokeTime = -10; // when we were last told to show something else
    QSizeF m_clear{600, 400}; // in unit pixels
    QPointF m_center; // when not following
    double m_zoom = 16.5;
    double m_userZoom = 0; // added by the driver's + and -
    double m_camHeading = 0;
    double m_tilt = 0;     // 0..1
    QPointF m_anchor;
    double m_unit = 1;

    Ground m_near, m_far;
    double m_groundZoom = 0;
    bool m_busy = false;
    bool m_tilesChanged = false;
    double m_groundTime = -10;
    QHash<QString, QImage> m_names;
};
