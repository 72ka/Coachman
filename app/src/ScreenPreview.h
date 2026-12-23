// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The car's screen on a page of the phone, to touch and try.
#pragma once

#include <QImage>
#include <QQuickPaintedItem>

class CarScreen;

class ScreenPreview : public QQuickPaintedItem
{
    Q_OBJECT
    // Off while the car shows it: there is one screen, in the car's size.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
public:
    explicit ScreenPreview(QQuickItem *parent = nullptr);
    static void setScreen(CarScreen *screen) { s_screen = screen; }

    bool active() const { return m_active; }
    void setActive(bool on);
    void paint(QPainter *painter) override;

signals:
    void activeChanged();

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseUngrabEvent() override;

private:
    QRectF shown() const; // where the picture lies in the item
    void refresh();

    static CarScreen *s_screen;
    QImage m_image; // painted on the main thread, drawn on Qt Quick's while that waits
    bool m_active = false;
    bool m_dirty = false;
};
