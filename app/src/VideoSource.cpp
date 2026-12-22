// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "VideoSource.h"

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>

namespace {

constexpr int kBitrate = 3000000;

GstFlowReturn onNewSample(GstAppSink *sink, gpointer user)
{
    GstSample *sample = gst_app_sink_pull_sample(sink);
    if (!sample)
        return GST_FLOW_OK;
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstVideoInfo info;
    GstVideoFrame frame;
    if (buffer && gst_video_info_from_caps(&info, gst_sample_get_caps(sample))
        && gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
        const uint8_t *planes[3];
        int strides[3];
        for (int i = 0; i < 3; ++i) {
            planes[i] = static_cast<const uint8_t *>(GST_VIDEO_FRAME_PLANE_DATA(&frame, i));
            strides[i] = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, i);
        }
        const qint64 pts = GST_BUFFER_PTS_IS_VALID(buffer) ? qint64(GST_BUFFER_PTS(buffer) / 1000) : 0;
        static_cast<VideoSource *>(user)->encode(planes, strides, pts);
        gst_video_frame_unmap(&frame);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

} // namespace

VideoSource::VideoSource(QObject *parent) : QObject(parent) {}

VideoSource::~VideoSource()
{
    stop();
}

void VideoSource::encode(const uint8_t *const planes[3], const int strides[3], qint64 ptsUs)
{
    coachman::Bytes out;
    if (m_encoder.encode(planes, strides, ptsUs, out) && !out.empty())
        emit accessUnit(QByteArray(reinterpret_cast<const char *>(out.data()), int(out.size())), ptsUs);
}

bool VideoSource::start(int width, int height, int fps, QString *error)
{
    stop();
    std::string why;
    if (!m_encoder.open(width, height, fps, kBitrate, why)) {
        if (error)
            *error = QString::fromStdString(why);
        return false;
    }

    const QString text = QStringLiteral(
        "videotestsrc is-live=true pattern=ball "
        "! video/x-raw,format=I420,width=%1,height=%2,framerate=%3/1 "
        "! appsink name=sink sync=false max-buffers=2 drop=true").arg(width).arg(height).arg(fps);
    GError *err = nullptr;
    GstElement *pipeline = gst_parse_launch(text.toUtf8().constData(), &err);
    if (!pipeline || err) {
        if (error)
            *error = err ? QString::fromUtf8(err->message) : QStringLiteral("could not build the picture source");
        if (err)
            g_error_free(err);
        if (pipeline)
            gst_object_unref(pipeline);
        m_encoder.close();
        return false;
    }

    GstElement *sink = gst_bin_get_by_name(GST_BIN(pipeline), "sink");
    GstAppSinkCallbacks callbacks = {};
    callbacks.new_sample = onNewSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(sink), &callbacks, this, nullptr);
    m_pipeline = pipeline;
    m_sink = sink;
    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        const QString reason = takeError();
        if (error)
            *error = reason.isEmpty() ? QStringLiteral("the picture source would not start") : reason;
        stop();
        return false;
    }
    return true;
}

QString VideoSource::takeError()
{
    if (!m_pipeline)
        return QString();
    QString text;
    GstBus *bus = gst_element_get_bus(m_pipeline);
    if (GstMessage *msg = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR)) {
        GError *err = nullptr;
        gst_message_parse_error(msg, &err, nullptr);
        text = QString::fromUtf8(err->message);
        g_error_free(err);
        gst_message_unref(msg);
    }
    gst_object_unref(bus);
    return text;
}

void VideoSource::stop()
{
    if (!m_pipeline)
        return;
    gst_element_set_state(m_pipeline, GST_STATE_NULL); // joins the streaming thread
    gst_object_unref(m_sink);
    gst_object_unref(m_pipeline);
    m_sink = nullptr;
    m_pipeline = nullptr;
    m_encoder.close();
}

void VideoSource::requestKeyframe()
{
    m_encoder.requestKeyframe();
}
