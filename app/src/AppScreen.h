// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// An Android app (Waze) on the car's screen. The root helper starts AppStream
// (tools/androidapp) in Sailfish's Android support, which shows the app on a hidden display
// and sends finished H.264 with Coachman's menu drawn over it.
#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QRect>
#include <QSize>
#include <QString>

class QLocalSocket;

class AppScreen : public QObject
{
    Q_OBJECT
public:
    explicit AppScreen(const QString &path = QStringLiteral("/run/coachman/usbd.app"), QObject *parent = nullptr);

    // component: package/activity. page: where in the video the app goes.
    void start(const QString &component, const QSize &video, const QRect &page, int fps);
    void stop();
    bool isRunning() const { return m_running; }
    void setPage(const QRect &page); // it moved, or changed its size
    void setShown(bool on); // no pictures are made while it is not; the app itself carries on
    void setOverlay(const QImage &overlay); // video size, transparent where the app shows
    void touch(const char *phase, const QPointF &p); // in the app's own coordinates
    void back() { send("back\n"); }
    void type(const QString &text) { send("text " + text.toUtf8().toHex() + "\n"); }
    void erase() { send("code 67\n"); } // KEYCODE_DEL
    void enter() { send("code 66\n"); }
    void requestKeyframe() { send("key\n"); }

    static int dpiFor(const QSize &page) { return qBound(120, qRound(160.0 * page.height() / 480), 480); }

signals:
    void accessUnit(const QByteArray &data, bool keyframe); // key pictures come with their SPS and PPS
    void typing(bool on); // a text field was entered or left
    void stopped(); // by itself: the app or Android ended, or the helper is missing
    void logLine(const QString &line);

private:
    void send(const QByteArray &data);
    void onData();
    void lost(const QString &why);

    QString m_path;
    QLocalSocket *m_socket;
    QByteArray m_start;
    QRect m_page;
    QByteArray m_buffer;
    QByteArray m_config;
    QImage m_overlay;
    bool m_running = false;
    bool m_shown = false;
};
