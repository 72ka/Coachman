// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ScreenPreview.h"

#include "CarScreen.h"

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

CarScreen *ScreenPreview::s_screen = nullptr;

namespace {
const QSize kSize(800, 480);
}

ScreenPreview::ScreenPreview(QQuickItem *parent)
    : QQuickPaintedItem(parent), m_image(kSize, QImage::Format_RGB32)
{
    m_image.fill(Qt::black);
    setAcceptedMouseButtons(Qt::LeftButton);
    if (s_screen)
        connect(s_screen, &CarScreen::changed, this, &ScreenPreview::refresh);
}

void ScreenPreview::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    refresh();
}

// Changes come in bunches: paint once for all of them.
void ScreenPreview::refresh()
{
    if (!m_active || m_dirty)
        return;
    m_dirty = true;
    QTimer::singleShot(15, this, [this] {
        m_dirty = false;
        if (!m_active)
            return;
        s_screen->paint(&m_image);
        update();
    });
}

QRectF ScreenPreview::shown() const
{
    const QSizeF size = QSizeF(kSize).scaled(QSizeF(width(), height()), Qt::KeepAspectRatio);
    return QRectF(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size);
}

void ScreenPreview::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->drawImage(shown(), m_image);
}

static void send(CarScreen *screen, CarScreen::Touch phase, const QPointF &p, const QRectF &shown)
{
    if (screen && !shown.isEmpty())
        screen->touch(phase, int((p.x() - shown.left()) * kSize.width() / shown.width()),
                      int((p.y() - shown.top()) * kSize.height() / shown.height()));
}

void ScreenPreview::mousePressEvent(QMouseEvent *e)
{
    setKeepMouseGrab(true); // panning the map must not turn the page
    if (m_active)
        send(s_screen, CarScreen::Touch::Down, e->localPos(), shown());
}

void ScreenPreview::mouseMoveEvent(QMouseEvent *e)
{
    if (m_active)
        send(s_screen, CarScreen::Touch::Move, e->localPos(), shown());
}

void ScreenPreview::mouseReleaseEvent(QMouseEvent *e)
{
    setKeepMouseGrab(false);
    if (m_active)
        send(s_screen, CarScreen::Touch::Up, e->localPos(), shown());
}

void ScreenPreview::mouseUngrabEvent()
{
    if (m_active)
        send(s_screen, CarScreen::Touch::Cancel, QPointF(), shown());
}
