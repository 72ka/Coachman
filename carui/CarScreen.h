// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the driver sees: draws Coachman's car screen into an image and turns
// touches and steering-wheel keys into signals. Needs only QtGui, so it also
// runs in the tests on a PC.
#pragma once

#include "Navigator.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QRectF>
#include <QString>
#include <QVector>

class QPainter;
class QTimer;

struct NowPlaying
{
    bool available = false; // a music player is running
    bool playing = false;
    bool canNext = false;
    bool canPrevious = false;
    bool canOpen = false; // none runs, but play can start one (named by player)
    bool opening = false;
    QString player;
    QString title;
    QString artist;
    QString album;
    qint64 lengthMs = 0;    // 0: unknown
    qint64 positionMs = -1; // when this was reported; -1: unknown

    bool operator==(const NowPlaying &o) const;
    bool operator!=(const NowPlaying &o) const { return !(*this == o); }
};

class CarScreen : public QObject
{
    Q_OBJECT
public:
    enum class Page { Home, Maps, Places, Music };
    enum class Touch { Down, Move, Up, Cancel };
    enum Button {
        None, NavHome, NavMaps, NavMusic, NavCar, OpenMusic, Previous, PlayPause, Next,
        ZoomIn, ZoomOut, Recenter, WhereTo, EndRoute, BackToMap,
        Place0, Place1, Place2, Place3, Place4 // must stay in a row
    };

    explicit CarScreen(QObject *parent = nullptr);

    // The video size, the part of it the car hides (split between both sides), and
    // the size of the car's touch coordinates (0: same as the video).
    void setDisplay(const QSize &video, const QSize &margin, const QSize &touch);
    void setNowPlaying(const NowPlaying &np);
    void setArt(const QImage &art);
    void setNavigator(Navigator *navigator); // without one there is no map

    void paint(QImage *image); // image: video size, Format_RGB32
    void touch(Touch phase, int x, int y);
    bool key(int androidKeycode, bool down); // false: not a key we use
    void tick(); // about once a second

    Page page() const { return m_page; }
    void setPage(Page page);
    QRectF buttonRect(Button b) const; // in video coordinates; empty if not shown

signals:
    void changed(); // paint again
    void playPause();
    void next();
    void previous();
    void showCar(); // go back to the car's own screen

private:
    struct Hit
    {
        Button button;
        QRectF rect;
        bool enabled;
    };

    void layout();
    Button hit(const QPointF &p) const;
    void activate(Button b);
    qint64 positionMs() const;
    bool showsProgress() const;
    qreal u(qreal v) const { return v * m_unit; } // 480ths of the visible height

    void paintRail(QPainter &p);
    void paintHome(QPainter &p);
    void paintMusic(QPainter &p);
    void paintMaps(QImage *image);
    void paintPlaces(QPainter &p);
    void paintTurn(QPainter &p, const QRectF &r, RouteStep::Turn turn);
    int paintWrapped(QPainter &p, const QRectF &r, const QString &text, qreal size, const QColor &color, int lines);
    QRectF mapArea() const;
    bool navigating() const { return m_navigator && m_navigator->navigating(); }
    QString headline() const;
    QString subline() const;
    void paintArt(QPainter &p, const QRectF &r);
    void paintControl(QPainter &p, Button b);
    void paintText(QPainter &p, const QRectF &r, const QString &text, qreal size, const QColor &color,
                   bool bold = false, int align = Qt::AlignLeft | Qt::AlignVCenter);

    QSize m_video{800, 480};
    QSize m_touchSize;
    QRectF m_area; // the visible part
    qreal m_unit = 1;
    Page m_page = Page::Home;
    QVector<Hit> m_hits;
    Button m_pressed = None;
    bool m_pressInside = false;
    NowPlaying m_np;
    QElapsedTimer m_npSince;
    QImage m_art;
    QImage m_scaledArt;
    int m_minute = -1;
    Navigator *m_navigator = nullptr;
    QTimer *m_frame;       // paints a moving map
    bool m_panning = false;
    QPointF m_panFrom;
};
