// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CarScreen.h"

#include <QDateTime>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QTimer>

namespace {
const QColor kText(0xf5, 0xf7, 0xfa);
const QColor kDim(0xa3, 0xaf, 0xc2);
const QColor kFaint(0x5b, 0x66, 0x78);
const QColor kPanel(0x1d, 0x26, 0x35);
const QColor kPressed(0x35, 0x44, 0x5c);
const QColor kBrass(0xf2, 0xb5, 0x44); // the lamps on a coach
const QColor kInk(0x14, 0x1a, 0x25);

QString clockText(qint64 ms)
{
    const qint64 s = ms / 1000;
    const QString mmss = QStringLiteral("%1:%2").arg(s / 60 % 60, s >= 3600 ? 2 : 1, 10, QLatin1Char('0'))
                             .arg(s % 60, 2, 10, QLatin1Char('0'));
    return s >= 3600 ? QStringLiteral("%1:").arg(s / 3600) + mmss : mmss;
}

QString timeOfDay(const QTime &t)
{
    const QLocale locale = QLocale::system();
    QString format = locale.timeFormat(QLocale::ShortFormat);
    format.remove(QStringLiteral(":ss"));
    return locale.toString(t, format);
}

QPainterPath triangle(qreal x0, qreal x1, qreal cy, qreal h) // points from x0 to x1
{
    QPainterPath t;
    t.moveTo(x0, cy - h / 2);
    t.lineTo(x1, cy);
    t.lineTo(x0, cy + h / 2);
    t.closeSubpath();
    return t;
}
} // namespace

bool NowPlaying::operator==(const NowPlaying &o) const
{
    return available == o.available && playing == o.playing && canNext == o.canNext && canPrevious == o.canPrevious
           && canOpen == o.canOpen && opening == o.opening && player == o.player && title == o.title && artist == o.artist && album == o.album
           && lengthMs == o.lengthMs && positionMs == o.positionMs;
}

CarScreen::CarScreen(QObject *parent) : QObject(parent), m_frame(new QTimer(this))
{
    m_frame->setSingleShot(true);
    m_frame->setInterval(45); // some 20 pictures a second
    connect(m_frame, &QTimer::timeout, this, &CarScreen::changed);
    setDisplay(m_video, QSize(0, 0), QSize());
}

void CarScreen::setDisplay(const QSize &video, const QSize &margin, const QSize &touch)
{
    m_video = video;
    const QSize shown(qMax(1, video.width() - margin.width()), qMax(1, video.height() - margin.height()));
    m_area = QRectF((video.width() - shown.width()) / 2, (video.height() - shown.height()) / 2, shown.width(),
                    shown.height());
    m_touchSize = touch.isEmpty() ? video : touch;
    // A narrow or square screen must still fit the buttons, which need 5:3.
    m_unit = qMin(m_area.height() / 480, m_area.width() / 800);
    m_pressed = None;
    m_scaledArt = QImage();
    layout();
    emit changed();
}

void CarScreen::setNowPlaying(const NowPlaying &np)
{
    if (np == m_np)
        return;
    m_np = np;
    m_npSince.start();
    layout();
    emit changed();
}

void CarScreen::setArt(const QImage &art)
{
    if (art.isNull() && m_art.isNull())
        return;
    m_art = art;
    m_scaledArt = QImage();
    emit changed();
}

void CarScreen::setNavigator(Navigator *navigator)
{
    m_navigator = navigator;
    connect(navigator, &Navigator::changed, this, [this] {
        if (m_page == Page::Maps) {
            layout();
            emit changed();
        }
    });
    connect(navigator, &Navigator::placesChanged, this, [this] {
        if (m_page == Page::Places) {
            layout();
            emit changed();
        }
    });
    connect(navigator->map(), &MapView::changed, this, [this] {
        if (m_page == Page::Maps)
            emit changed();
    });
}

QRectF CarScreen::mapArea() const
{
    return m_area.adjusted(u(104), 0, 0, 0);
}

void CarScreen::setPage(Page page)
{
    if (page == m_page)
        return;
    m_page = page;
    m_pressed = None;
    layout();
    emit changed();
}

void CarScreen::tick()
{
    const int minute = QTime::currentTime().minute();
    if (minute != m_minute || (m_page == Page::Music && m_np.playing && showsProgress())) {
        m_minute = minute;
        emit changed();
    }
}

qint64 CarScreen::positionMs() const
{
    qint64 pos = m_np.positionMs;
    if (m_np.playing && m_npSince.isValid())
        pos += m_npSince.elapsed();
    return qBound<qint64>(0, pos, m_np.lengthMs);
}

bool CarScreen::showsProgress() const
{
    return m_np.lengthMs > 0 && m_np.positionMs >= 0;
}

// ---- layout and input ----

void CarScreen::layout()
{
    m_hits.clear();
    const QRectF &a = m_area;
    const qreal part = a.height() / 4;
    const Button nav[] = {NavHome, NavMaps, NavMusic, NavCar};
    for (int i = 0; i < 4; ++i)
        m_hits.append({nav[i], QRectF(a.left(), a.top() + i * part, u(104), part), true});

    if (m_page == Page::Maps && m_navigator) {
        const QRectF m = mapArea();
        m_hits.append({ZoomIn, QRectF(m.right() - u(84), m.top() + u(16), u(68), u(68)), true});
        m_hits.append({ZoomOut, QRectF(m.right() - u(84), m.top() + u(96), u(68), u(68)), true});
        if (!m_navigator->map()->following())
            m_hits.append({Recenter, QRectF(m.right() - u(84), m.top() + u(176), u(68), u(68)), true});
        if (navigating() || !m_navigator->destination().isEmpty())
            m_hits.append({EndRoute, QRectF(m.left() + u(256), m.bottom() - u(92), u(60), u(76)), true});
        else
            m_hits.append({WhereTo, QRectF(m.left() + u(16), m.bottom() - u(92), u(250), u(76)), true});
        return;
    }
    if (m_page == Page::Places && m_navigator) {
        const QRectF m = mapArea();
        m_hits.append({BackToMap, QRectF(m.left() + u(10), m.top() + u(8), u(72), u(64)), true});
        const int count = qMin(5, m_navigator->places().size());
        for (int i = 0; i < count; ++i)
            m_hits.append({Button(Place0 + i), QRectF(m.left() + u(16), m.top() + u(78 + i * 79), m.width() - u(32), u(72)), true});
        return;
    }

    const bool on = m_np.available;
    const bool play = on || (m_np.canOpen && !m_np.opening);
    if (m_page == Page::Home) {
        const QRectF card(a.left() + u(124), a.bottom() - u(290), a.width() - u(144), u(270));
        // Right of the picture: the title on top, the controls at the bottom.
        const qreal x = card.left() + u(290);
        const qreal gap = (card.right() - u(20) - x) / 3;
        const qreal y = card.bottom() - u(116);
        m_hits.append({Previous, QRectF(x, y, gap, u(100)), on && m_np.canPrevious});
        m_hits.append({PlayPause, QRectF(x + gap, y, gap, u(100)), play});
        m_hits.append({Next, QRectF(x + 2 * gap, y, gap, u(100)), on && m_np.canNext});
        m_hits.append({OpenMusic, card, true}); // last: the controls lie on top of it
    } else {
        const qreal x = a.left() + u(430);
        const qreal gap = (a.right() - u(20) - x) / 3;
        const qreal y = a.bottom() - u(150);
        m_hits.append({Previous, QRectF(x, y, gap, u(130)), on && m_np.canPrevious});
        m_hits.append({PlayPause, QRectF(x + gap, y, gap, u(130)), play});
        m_hits.append({Next, QRectF(x + 2 * gap, y, gap, u(130)), on && m_np.canNext});
    }
}

QRectF CarScreen::buttonRect(Button b) const
{
    for (const Hit &h : m_hits)
        if (h.button == b)
            return h.rect;
    return QRectF();
}

CarScreen::Button CarScreen::hit(const QPointF &p) const
{
    for (const Hit &h : m_hits)
        if (h.rect.contains(p))
            return h.enabled ? h.button : None;
    return None;
}

void CarScreen::touch(Touch phase, int x, int y)
{
    // Cars that hide part of the video usually count touches from the visible part.
    const QRectF target = m_touchSize == m_video ? QRectF(QPointF(0, 0), QSizeF(m_video)) : m_area;
    const QPointF p(target.left() + x * target.width() / m_touchSize.width(),
                    target.top() + y * target.height() / m_touchSize.height());
    const Button before = m_pressInside ? m_pressed : None;
    if (phase == Touch::Down)
        m_panning = m_page == Page::Maps && m_navigator && mapArea().contains(p) && hit(p) == None;
    if (m_panning) {
        // A little play first, so that a tap does not let go of our position.
        if (phase == Touch::Down)
            m_panFrom = p;
        else if (phase == Touch::Move
                 && (!m_navigator->map()->following() || (p - m_panFrom).manhattanLength() > u(14))) {
            m_navigator->map()->pan(p - m_panFrom);
            m_panFrom = p;
            layout();
        }
        if (phase == Touch::Up || phase == Touch::Cancel)
            m_panning = false;
        return;
    }
    switch (phase) {
    case Touch::Down:
        m_pressed = hit(p);
        m_pressInside = m_pressed != None;
        break;
    case Touch::Move:
        m_pressInside = m_pressed != None && hit(p) == m_pressed;
        break;
    case Touch::Up: {
        const Button b = m_pressed != None && hit(p) == m_pressed ? m_pressed : None;
        m_pressed = None;
        m_pressInside = false;
        if (b != None)
            activate(b);
        break;
    }
    case Touch::Cancel:
        m_pressed = None;
        m_pressInside = false;
        break;
    }
    if ((m_pressInside ? m_pressed : None) != before)
        emit changed();
}

void CarScreen::activate(Button b)
{
    switch (b) {
    case NavHome: setPage(Page::Home); break;
    case NavMaps: setPage(Page::Maps); break;
    case WhereTo: setPage(Page::Places); break;
    case BackToMap: setPage(Page::Maps); break;
    case ZoomIn: m_navigator->map()->zoomBy(0.7); break;
    case ZoomOut: m_navigator->map()->zoomBy(-0.7); break;
    case Recenter:
        m_navigator->map()->recenter();
        layout();
        break;
    case EndRoute: m_navigator->stop(); break;
    case Place0:
    case Place1:
    case Place2:
    case Place3:
    case Place4: {
        const QVariantMap place = m_navigator->places().value(b - Place0).toMap();
        setPage(Page::Maps);
        m_navigator->go(place);
        break;
    }
    case NavMusic:
    case OpenMusic: setPage(Page::Music); break;
    case NavCar: emit showCar(); break;
    case Previous: emit previous(); break;
    case PlayPause: emit playPause(); break;
    case Next: emit next(); break;
    case None: break;
    }
}

bool CarScreen::key(int code, bool down)
{
    Button b = None;
    switch (code) {
    case 3: b = NavHome; break;       // KEYCODE_HOME
    case 79:                          // HEADSETHOOK
    case 85: b = PlayPause; break;    // MEDIA_PLAY_PAUSE
    case 87: b = Next; break;         // MEDIA_NEXT
    case 88: b = Previous; break;     // MEDIA_PREVIOUS
    case 126:                         // MEDIA_PLAY
        if (!m_np.playing)
            b = PlayPause;
        break;
    case 86:                          // MEDIA_STOP
    case 127:                         // MEDIA_PAUSE
        if (m_np.playing)
            b = PlayPause;
        break;
    case 209: b = NavMusic; break;    // MUSIC
    default: return false;
    }
    if (down && b != None)
        activate(b);
    return true;
}

// ---- drawing ----

void CarScreen::paint(QImage *image)
{
    m_minute = QTime::currentTime().minute();
    const bool maps = m_page == Page::Maps && m_navigator;
    if (maps)
        paintMaps(image);
    QPainter p(image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    QLinearGradient bg(0, 0, 0, m_video.height());
    bg.setColorAt(0, QColor(0x14, 0x1b, 0x28));
    bg.setColorAt(1, QColor(0x0b, 0x0f, 0x17));
    if (maps) {
        p.fillRect(QRectF(m_area.left(), m_area.top(), u(104), m_area.height()), bg);
        paintRail(p);
        return;
    }
    p.fillRect(image->rect(), bg);
    paintRail(p);
    if (m_page == Page::Home)
        paintHome(p);
    else if (m_page == Page::Places)
        paintPlaces(p);
    else if (m_page == Page::Maps)
        paintText(p, mapArea(), tr("No map in this version"), 28, kDim, false, Qt::AlignCenter);
    else
        paintMusic(p);
}

void CarScreen::paintText(QPainter &p, const QRectF &r, const QString &text, qreal size, const QColor &color,
                          bool bold, int align)
{
    QFont f = p.font();
    f.setPixelSize(qMax(1, qRound(u(size))));
    f.setBold(bold);
    p.setFont(f);
    p.setPen(color);
    p.drawText(r, align | Qt::TextSingleLine, QFontMetricsF(f).elidedText(text, Qt::ElideRight, r.width()));
}

void CarScreen::paintRail(QPainter &p)
{
    p.fillRect(QRectF(m_area.left(), m_area.top(), u(104), m_area.height()), QColor(0, 0, 0, 70));
    for (const Hit &h : m_hits) {
        if (h.button != NavHome && h.button != NavMaps && h.button != NavMusic && h.button != NavCar)
            continue;
        const bool current = (h.button == NavHome && m_page == Page::Home)
                             || (h.button == NavMaps && (m_page == Page::Maps || m_page == Page::Places))
                             || (h.button == NavMusic && m_page == Page::Music);
        if (m_pressInside && m_pressed == h.button)
            p.fillRect(h.rect, kPressed);
        if (current)
            p.fillRect(QRectF(h.rect.left(), h.rect.top() + u(16), u(5), h.rect.height() - u(32)), kBrass);
        const QColor c = current ? kBrass : kDim;
        const QPointF o = h.rect.center() - QPointF(0, u(16));
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        QPainterPath path;
        if (h.button == NavHome) {
            path.moveTo(o + QPointF(0, -u(24)));
            path.lineTo(o + QPointF(u(27), 0));
            path.lineTo(o + QPointF(u(18), 0));
            path.lineTo(o + QPointF(u(18), u(22)));
            path.lineTo(o + QPointF(u(6), u(22)));
            path.lineTo(o + QPointF(u(6), u(8)));
            path.lineTo(o + QPointF(-u(6), u(8)));
            path.lineTo(o + QPointF(-u(6), u(22)));
            path.lineTo(o + QPointF(-u(18), u(22)));
            path.lineTo(o + QPointF(-u(18), 0));
            path.lineTo(o + QPointF(-u(27), 0));
            path.closeSubpath();
            p.drawPath(path);
        } else if (h.button == NavMaps) {
            path.moveTo(o + QPointF(0, -u(26)));
            path.lineTo(o + QPointF(u(21), u(24)));
            path.lineTo(o + QPointF(0, u(13)));
            path.lineTo(o + QPointF(-u(21), u(24)));
            path.closeSubpath();
            p.drawPath(path);
        } else if (h.button == NavMusic) {
            p.drawEllipse(o + QPointF(-u(12), u(15)), u(9), u(7));
            p.drawEllipse(o + QPointF(u(15), u(10)), u(9), u(7));
            path.moveTo(o + QPointF(-u(7), u(15)));
            path.lineTo(o + QPointF(-u(7), -u(18)));
            path.lineTo(o + QPointF(u(24), -u(24)));
            path.lineTo(o + QPointF(u(24), u(10)));
            path.lineTo(o + QPointF(u(20), u(10)));
            path.lineTo(o + QPointF(u(20), -u(12)));
            path.lineTo(o + QPointF(-u(3), -u(8)));
            path.lineTo(o + QPointF(-u(3), u(15)));
            path.closeSubpath();
            p.drawPath(path);
        } else {
            path.moveTo(o + QPointF(-u(28), u(12)));
            path.lineTo(o + QPointF(-u(28), -u(2)));
            path.lineTo(o + QPointF(-u(19), -u(6)));
            path.lineTo(o + QPointF(-u(12), -u(19)));
            path.lineTo(o + QPointF(u(10), -u(19)));
            path.lineTo(o + QPointF(u(20), -u(6)));
            path.lineTo(o + QPointF(u(28), -u(2)));
            path.lineTo(o + QPointF(u(28), u(12)));
            path.closeSubpath();
            p.drawPath(path);
            p.setBrush(kInk);
            p.drawEllipse(o + QPointF(-u(15), u(12)), u(9), u(9));
            p.drawEllipse(o + QPointF(u(15), u(12)), u(9), u(9));
            p.setBrush(c);
            p.drawEllipse(o + QPointF(-u(15), u(12)), u(6), u(6));
            p.drawEllipse(o + QPointF(u(15), u(12)), u(6), u(6));
        }
        paintText(p, QRectF(h.rect.left(), o.y() + u(28), h.rect.width(), u(28)),
                  h.button == NavHome ? tr("Home") : h.button == NavMaps ? tr("Maps") : h.button == NavMusic ? tr("Music") : tr("Car"), 19, c, current,
                  Qt::AlignCenter);
    }
}

QString CarScreen::headline() const
{
    if (m_np.available && !m_np.title.isEmpty())
        return m_np.title;
    return m_np.player.isEmpty() ? tr("No music yet") : m_np.player;
}

QString CarScreen::subline() const
{
    if (m_np.available)
        return m_np.title.isEmpty() ? tr("Choose a song on the phone") : m_np.artist;
    return m_np.opening ? tr("Opening…") : m_np.canOpen ? tr("Press play to open it") : tr("Start it on the phone");
}

void CarScreen::paintHome(QPainter &p)
{
    const QLocale locale = QLocale::system();
    const QDateTime now = QDateTime::currentDateTime();
    const QRectF card = buttonRect(OpenMusic);
    const QRectF top(card.left(), m_area.top(), card.width(), card.top() - m_area.top());
    paintText(p, QRectF(top.left(), top.center().y() - u(66), top.width(), u(88)),
              timeOfDay(now.time()), 80, kText, true);
    paintText(p, QRectF(top.left() + u(3), top.center().y() + u(24), top.width(), u(36)),
              locale.toString(now.date(), QStringLiteral("dddd, MMMM d")), 26, kDim);

    p.setPen(Qt::NoPen);
    p.setBrush(m_pressInside && m_pressed == OpenMusic ? kPressed : kPanel);
    p.drawRoundedRect(card, u(18), u(18));
    paintArt(p, QRectF(card.left() + u(20), card.top() + u(20), u(230), u(230)));
    const QRectF text(card.left() + u(276), card.top() + u(30), card.width() - u(300), u(100));
    paintText(p, QRectF(text.left(), text.top(), text.width(), u(44)), headline(), 32, kText, true);
    paintText(p, QRectF(text.left(), text.top() + u(48), text.width(), u(34)),
              subline(), 24, kDim);
    paintControl(p, Previous);
    paintControl(p, PlayPause);
    paintControl(p, Next);
}

void CarScreen::paintMusic(QPainter &p)
{
    const qreal side = u(290);
    const QRectF art(m_area.left() + u(124), m_area.center().y() - side / 2, side, side);
    paintArt(p, art);

    const qreal x = m_area.left() + u(440);
    const qreal w = m_area.right() - u(24) - x;
    qreal y = m_area.center().y() - u(180);
    const bool on = m_np.available;
    if (on && !m_np.title.isEmpty())
        paintText(p, QRectF(x, y, w, u(28)), m_np.player, 20, kBrass);
    QString title = headline();
    QFont f = p.font();
    f.setPixelSize(qMax(1, qRound(u(34))));
    f.setBold(true);
    const QFontMetricsF metrics(f);
    if (metrics.width(title) > w) { // two lines, broken at the last space that fits
        int cut = title.size();
        while (cut > 0 && metrics.width(title.left(cut)) > w)
            cut = title.left(cut).lastIndexOf(QLatin1Char(' '));
        if (cut > 0) {
            paintText(p, QRectF(x, y + u(36), w, u(48)), title.left(cut), 34, kText, true);
            title = title.mid(cut + 1);
            y += u(42);
        }
    }
    paintText(p, QRectF(x, y + u(36), w, u(48)), title, 34, kText, true);
    paintText(p, QRectF(x, y + u(88), w, u(36)), subline(), 25, kDim);
    paintText(p, QRectF(x, y + u(124), w, u(30)), m_np.album, 21, kFaint);

    if (showsProgress()) {
        const qint64 pos = positionMs();
        const QRectF bar(x, y + u(176), w, u(8));
        p.setPen(Qt::NoPen);
        p.setBrush(kPressed);
        p.drawRoundedRect(bar, u(4), u(4));
        p.setBrush(kBrass);
        p.drawRoundedRect(QRectF(bar.left(), bar.top(), qMax(bar.height(), bar.width() * pos / m_np.lengthMs),
                                 bar.height()), u(4), u(4));
        const QRectF times(x, bar.bottom() + u(4), w, u(26));
        paintText(p, times, clockText(pos), 19, kDim);
        paintText(p, times, clockText(m_np.lengthMs), 19, kDim, false, Qt::AlignRight | Qt::AlignVCenter);
    }
    paintControl(p, Previous);
    paintControl(p, PlayPause);
    paintControl(p, Next);
}

// Up to so many lines; returns how many it took.
int CarScreen::paintWrapped(QPainter &p, const QRectF &r, const QString &text, qreal size, const QColor &color, int lines)
{
    QFont f = p.font();
    f.setPixelSize(qMax(1, qRound(u(size))));
    f.setBold(true);
    const QFontMetricsF metrics(f);
    QString rest = text;
    int line = 0;
    for (; line < lines && !rest.isEmpty(); ++line) {
        int cut = rest.size();
        if (line + 1 < lines)
            while (cut > 0 && metrics.width(rest.left(cut)) > r.width())
                cut = rest.left(cut).lastIndexOf(QLatin1Char(' '));
        if (cut <= 0)
            cut = rest.size();
        paintText(p, QRectF(r.left(), r.top() + line * u(size * 1.25), r.width(), u(size * 1.25)), rest.left(cut), size,
                  color, true);
        rest = rest.mid(cut + 1);
    }
    return line;
}

void CarScreen::paintMaps(QImage *image)
{
    MapView *map = m_navigator->map();
    const NavState nav = m_navigator->state();
    const QRectF area = mapArea();
    const bool panel = nav.active || !nav.message.isEmpty();
    map->paint(image, area, area.adjusted(panel ? u(326) : u(16), u(10), -u(panel ? 24 : 96), -u(24)), m_unit);
    if (map->moving())
        m_frame->start();

    QPainter p(image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    const QColor card(0x16, 0x1b, 0x24, 238), banner(0x06, 0x4a, 0x74, 245);
    const auto round = [&](const QRectF &r, const QColor &c, qreal radius) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(r, radius, radius);
    };
    const qreal left = area.left() + u(16);

    if (nav.active) {
        QRectF top(left, area.top() + u(16), u(300), u(nav.then.isEmpty() ? 178 : 232));
        round(top, card, u(18));
        QPainterPath shape;
        shape.setFillRule(Qt::WindingFill);
        const QRectF blue(top.left(), top.top(), top.width(), u(178));
        shape.addRoundedRect(blue, u(18), u(18));
        if (!nav.then.isEmpty())
            shape.addRect(blue.adjusted(0, u(40), 0, 0));
        p.setBrush(banner);
        p.drawPath(shape);
        paintTurn(p, QRectF(blue.left() + u(18), blue.top() + u(14), u(72), u(72)), nav.turn);
        paintText(p, QRectF(blue.left() + u(106), blue.top() + u(14), blue.width() - u(118), u(72)), nav.distance, 46, kText, true);
        paintWrapped(p, blue.adjusted(u(20), u(98), -u(14), 0), nav.text, 26, QColor(0xd6, 0xe8, 0xf7), 2);
        if (!nav.then.isEmpty())
            paintText(p, QRectF(blue.left() + u(20), blue.bottom(), blue.width() - u(32), u(54)),
                      tr("Then: %1").arg(nav.then.left(1).toLower() + nav.then.mid(1)), 21, kDim);

        const QRectF trip(left, area.bottom() - u(92), u(300), u(76));
        round(trip, card, u(18));
        paintText(p, QRectF(trip.left() + u(18), trip.top(), u(104), trip.height()), nav.minutes, 29, QColor(0x6f, 0xd0, 0x7c), true);
        paintText(p, QRectF(trip.left() + u(126), trip.top() + u(8), u(114), u(32)), nav.arrival, 23, kText, true);
        paintText(p, QRectF(trip.left() + u(126), trip.top() + u(38), u(114), u(30)), nav.left, 21, kDim);
    } else if (!nav.message.isEmpty()) {
        const QRectF box(left, area.top() + u(16), u(300), u(92));
        round(box, card, u(18));
        paintWrapped(p, box.adjusted(u(20), u(14), -u(14), 0), nav.message, 25, kText, 2);
        if (!m_navigator->destination().isEmpty())
            round(QRectF(left, area.bottom() - u(92), u(300), u(76)), card, u(18));
        if (!m_navigator->destination().isEmpty())
            paintText(p, QRectF(left + u(18), area.bottom() - u(92), u(216), u(76)), m_navigator->destination(), 24, kText, true);
    } else if (!m_navigator->hasFix()) {
        const QRectF box(left, area.top() + u(16), u(230), u(56));
        round(box, card, u(28));
        paintText(p, box, tr("Waiting for GPS"), 23, kDim, false, Qt::AlignCenter);
    }

    if (!nav.speed.isEmpty()) {
        const QRectF box(area.right() - u(116), area.bottom() - u(66), u(100), u(48));
        round(box, card, u(24));
        paintText(p, box, nav.speed, 22, kText, true, Qt::AlignCenter);
    }

    for (const Hit &h : m_hits) {
        const bool pressed = m_pressInside && m_pressed == h.button;
        const QPointF c = h.rect.center();
        QPen pen(kText, u(5), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        switch (h.button) {
        case ZoomIn:
        case ZoomOut:
        case Recenter:
            round(h.rect, pressed ? kPressed : card, h.rect.width() / 2);
            p.setPen(pen);
            if (h.button != Recenter)
                p.drawLine(c - QPointF(u(13), 0), c + QPointF(u(13), 0));
            if (h.button == ZoomIn)
                p.drawLine(c - QPointF(0, u(13)), c + QPointF(0, u(13)));
            if (h.button == Recenter) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0x7f, 0xb4, 0xff));
                QPainterPath arrow;
                arrow.moveTo(c + QPointF(0, -u(18)));
                arrow.lineTo(c + QPointF(u(14), u(15)));
                arrow.lineTo(c + QPointF(0, u(8)));
                arrow.lineTo(c + QPointF(-u(14), u(15)));
                arrow.closeSubpath();
                p.drawPath(arrow);
            }
            break;
        case WhereTo: {
            round(h.rect, pressed ? kPressed : card, h.rect.height() / 2);
            p.setPen(QPen(kBrass, u(4), Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            const QPointF o(h.rect.left() + u(40), c.y() - u(3));
            p.drawEllipse(o, u(11), u(11));
            p.drawLine(o + QPointF(u(8), u(8)), o + QPointF(u(17), u(17)));
            paintText(p, h.rect.adjusted(u(72), 0, -u(16), 0), tr("Where to?"), 28, kText, true);
            break;
        }
        case EndRoute:
            if (pressed)
                round(h.rect, kPressed, u(18));
            p.setPen(QPen(QColor(0xff, 0x8a, 0x80), u(5), Qt::SolidLine, Qt::RoundCap));
            p.drawLine(c - QPointF(u(11), u(11)), c + QPointF(u(11), u(11)));
            p.drawLine(c - QPointF(u(11), -u(11)), c + QPointF(u(11), -u(11)));
            break;
        default: break;
        }
    }
    // The map's makers ask for this.
    paintText(p, QRectF(area.right() - u(330), area.bottom() - u(18), u(324), u(17)),
              QStringLiteral("© OpenStreetMap, OpenMapTiles"), 12, QColor(0xc3, 0xca, 0xd6, 170), false,
              Qt::AlignRight | Qt::AlignVCenter);
}

void CarScreen::paintPlaces(QPainter &p)
{
    const QRectF m = mapArea();
    const QRectF back = buttonRect(BackToMap);
    const QPointF c = back.center();
    if (m_pressInside && m_pressed == BackToMap) {
        p.setPen(Qt::NoPen);
        p.setBrush(kPressed);
        p.drawRoundedRect(back, u(16), u(16));
    }
    p.setPen(QPen(kText, u(5), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(c + QPointF(u(7), -u(14)), c + QPointF(-u(7), 0));
    p.drawLine(c + QPointF(-u(7), 0), c + QPointF(u(7), u(14)));
    paintText(p, QRectF(back.right() + u(8), back.top(), u(400), back.height()), tr("Where to?"), 32, kText, true);

    const QVariantList places = m_navigator->places();
    if (places.isEmpty())
        paintText(p, m, tr("Search for a place on the phone first"), 26, kDim, false, Qt::AlignCenter);
    for (int i = 0; i < qMin(5, places.size()); ++i) {
        const QVariantMap place = places[i].toMap();
        const QString kind = place.value(QStringLiteral("kind")).toString();
        const QRectF r = buttonRect(Button(Place0 + i));
        p.setPen(Qt::NoPen);
        p.setBrush(m_pressInside && m_pressed == Place0 + i ? kPressed : kPanel);
        p.drawRoundedRect(r, u(16), u(16));
        const QString name = place.value(QStringLiteral("name")).toString();
        const QString detail = place.value(QStringLiteral("detail")).toString();
        const bool named = kind == QLatin1String("home") || kind == QLatin1String("work");
        p.setBrush(named ? kBrass : kFaint);
        p.drawEllipse(QPointF(r.left() + u(34), r.center().y()), u(9), u(9));
        const QRectF text = r.adjusted(u(66), u(7), -u(16), -u(7));
        const bool two = named || !detail.isEmpty();
        paintText(p, two ? QRectF(text.left(), text.top(), text.width(), u(32)) : text,
                  !named ? name : kind == QLatin1String("home") ? tr("Home") : tr("Work"), 25, kText, true);
        paintText(p, QRectF(text.left(), text.top() + u(31), text.width(), u(27)), named ? name : detail, 19, kDim);
    }
}

void CarScreen::paintTurn(QPainter &p, const QRectF &r, RouteStep::Turn turn)
{
    using Turn = RouteStep::Turn;
    const qreal s = r.width() / 72;
    p.save();
    p.translate(r.center());
    p.scale(s, s);
    p.setPen(QPen(kText, 9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const auto head = [&](const QPointF &tip, qreal degrees) { // an arrowhead; 0 points up
        p.save();
        p.translate(tip);
        p.rotate(degrees);
        p.drawPolyline(QPolygonF({QPointF(-13, 13), QPointF(0, 0), QPointF(13, 13)}));
        p.restore();
    };
    qreal angle = 0;
    switch (turn) {
    case Turn::SlightLeft: case Turn::KeepLeft: case Turn::RampLeft: angle = -40; break;
    case Turn::Left: angle = -90; break;
    case Turn::SharpLeft: angle = -135; break;
    case Turn::SlightRight: case Turn::KeepRight: case Turn::RampRight: case Turn::Merge: angle = 40; break;
    case Turn::Right: angle = 90; break;
    case Turn::SharpRight: angle = 135; break;
    default: break;
    }
    if (turn == Turn::Arrive) {
        p.setPen(Qt::NoPen);
        p.setBrush(kText);
        QPainterPath pin;
        pin.moveTo(0, 30);
        pin.cubicTo(-6, 12, -21, 8, -21, -9);
        pin.arcTo(QRectF(-21, -30, 42, 42), 180, -180);
        pin.cubicTo(21, 8, 6, 12, 0, 30);
        pin.addEllipse(QPointF(0, -9), 8, 8);
        p.drawPath(pin);
    } else if (turn == Turn::UTurn) {
        QPainterPath path(QPointF(16, 30));
        path.lineTo(16, -8);
        path.arcTo(QRectF(-16, -24, 32, 32), 0, 180);
        path.lineTo(-16, 20);
        p.drawPath(path);
        head(QPointF(-16, 22), 180);
    } else if (turn == Turn::Roundabout) {
        p.drawEllipse(QPointF(0, 2), 14, 14);
        p.drawLine(QPointF(0, 32), QPointF(0, 18));
        p.drawLine(QPointF(0, -13), QPointF(0, -28));
        head(QPointF(0, -30), 0);
    } else if (angle == 0) {
        p.drawLine(QPointF(0, 30), QPointF(0, -28));
        head(QPointF(0, -30), 0);
    } else {
        const qreal rad = qDegreesToRadians(angle);
        const QPointF bend(angle < 0 ? 12 : -12, qAbs(angle) > 90 ? -18 : qAbs(angle) == 90 ? -10 : 2);
        const QPointF tip = bend + QPointF(std::sin(rad), -std::cos(rad)) * 36;
        p.drawPolyline(QPolygonF({QPointF(bend.x(), 30), bend, tip}));
        head(tip, angle);
    }
    p.restore();
}

void CarScreen::paintArt(QPainter &p, const QRectF &r)
{
    QPainterPath clip;
    clip.addRoundedRect(r, u(14), u(14));
    if (!m_art.isNull() && m_np.available) {
        const QSize size = r.size().toSize();
        if (m_scaledArt.size() != size) {
            const QImage big = m_art.scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            m_scaledArt = big.copy((big.width() - size.width()) / 2, (big.height() - size.height()) / 2,
                                   size.width(), size.height());
        }
        p.save();
        p.setClipPath(clip);
        p.drawImage(r.topLeft(), m_scaledArt);
        p.restore();
        return;
    }
    p.fillPath(clip, QColor(0x2b, 0x37, 0x4b)); // a record
    const QPointF c = r.center();
    p.setPen(Qt::NoPen);
    p.setBrush(kInk);
    p.drawEllipse(c, r.width() * 0.36, r.width() * 0.36);
    p.setBrush(kBrass);
    p.drawEllipse(c, r.width() * 0.12, r.width() * 0.12);
    p.setBrush(kInk);
    p.drawEllipse(c, r.width() * 0.025, r.width() * 0.025);
}

void CarScreen::paintControl(QPainter &p, Button b)
{
    const Hit *h = nullptr;
    for (const Hit &i : m_hits)
        if (i.button == b)
            h = &i;
    if (!h)
        return;
    const QPointF c = h->rect.center();
    const bool main = b == PlayPause;
    const bool pressed = m_pressInside && m_pressed == b;
    const qreal r = qMin(h->rect.width(), h->rect.height()) / 2 - u(4);
    p.setPen(Qt::NoPen);
    if (main && h->enabled) {
        p.setBrush(pressed ? kBrass.darker(130) : kBrass);
        p.drawEllipse(c, r, r);
    } else if (pressed) {
        p.setBrush(QColor(255, 255, 255, 45));
        p.drawEllipse(c, r, r);
    }
    p.setBrush(!h->enabled ? kFaint : main ? kInk : kText);
    if (main && m_np.playing) {
        p.drawRoundedRect(QRectF(c.x() - r * 0.36, c.y() - r * 0.42, r * 0.24, r * 0.84), u(3), u(3));
        p.drawRoundedRect(QRectF(c.x() + r * 0.12, c.y() - r * 0.42, r * 0.24, r * 0.84), u(3), u(3));
    } else if (main) {
        p.drawPath(triangle(c.x() - r * 0.28, c.x() + r * 0.48, c.y(), r * 0.92));
    } else {
        const qreal d = b == Next ? 1 : -1;
        p.drawPath(triangle(c.x() - d * r * 0.5, c.x() + d * r * 0.02, c.y(), r * 0.72));
        p.drawPath(triangle(c.x() - d * r * 0.02, c.x() + d * r * 0.42, c.y(), r * 0.72));
        const qreal bx = c.x() + d * r * 0.47;
        p.drawRoundedRect(QRectF(bx - r * 0.05, c.y() - r * 0.36, r * 0.1, r * 0.72), u(2), u(2));
    }
}
