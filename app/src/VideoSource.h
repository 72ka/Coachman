// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Produces the H.264 stream for the car screen. For the first milestone this
// is a moving GStreamer test pattern; later it will be the Coachman car UI
// rendered off-screen.
#pragma once

#include "H264Encoder.h"

#include <QByteArray>
#include <QObject>
#include <QString>

typedef struct _GstElement GstElement;

class VideoSource : public QObject
{
    Q_OBJECT
public:
    explicit VideoSource(QObject *parent = nullptr);
    ~VideoSource();

    bool start(int width, int height, int fps, QString *error);
    void stop();
    bool isRunning() const { return m_pipeline != nullptr; }
    QString takeError(); // an error since the last call, if any
    void requestKeyframe();

    // Called on a GStreamer thread.
    void encode(const uint8_t *const planes[3], const int strides[3], qint64 ptsUs);

signals:
    // Delivered on the GStreamer thread; connect with Qt::QueuedConnection.
    void accessUnit(const QByteArray &data, qint64 ptsUs);

private:
    GstElement *m_pipeline = nullptr;
    GstElement *m_sink = nullptr;
    coachman::H264Encoder m_encoder;
};
