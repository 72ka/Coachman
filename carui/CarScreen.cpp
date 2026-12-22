// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CarScreen.h"

#include <QDateTime>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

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

CarScreen::CarScreen(QObject *parent) : QObject(parent)
{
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
    const qreal third = a.height() / 3;
    const Button nav[] = {NavHome, NavMusic, NavCar};
    for (int i = 0; i < 3; ++i)
        m_hits.append({nav[i], QRectF(a.left(), a.top() + i * third, u(104), third), true});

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
    QPainter p(image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    QLinearGradient bg(0, 0, 0, m_video.height());
    bg.setColorAt(0, QColor(0x14, 0x1b, 0x28));
    bg.setColorAt(1, QColor(0x0b, 0x0f, 0x17));
    p.fillRect(image->rect(), bg);
    paintRail(p);
    if (m_page == Page::Home)
        paintHome(p);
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
        if (h.button != NavHome && h.button != NavMusic && h.button != NavCar)
            continue;
        const bool current = (h.button == NavHome && m_page == Page::Home)
                             || (h.button == NavMusic && m_page == Page::Music);
        if (m_pressInside && m_pressed == h.button)
            p.fillRect(h.rect, kPressed);
        if (current)
            p.fillRect(QRectF(h.rect.left(), h.rect.top() + u(24), u(5), h.rect.height() - u(48)), kBrass);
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
                  h.button == NavHome ? tr("Home") : h.button == NavMusic ? tr("Music") : tr("Car"), 19, c, current,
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
