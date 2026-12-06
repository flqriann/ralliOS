#include "video/GstUtil.h"

#include "video/FrameSource.h"

#include <gst/app/gstappsink.h>
#include <gst/video/video.h>

#include <QImage>

#include <map>
#include <mutex>

namespace gstutil {

GstElement *parsePipeline(const QString &description)
{
    GError *error = nullptr;
    GstElement *pipeline = gst_parse_launch(description.toUtf8().constData(), &error);
    if (error) {
        qWarning("GStreamer: %s\n  Pipeline: %s", error->message, qPrintable(description));
        g_error_free(error);
        if (pipeline)
            gst_object_unref(pipeline);
        return nullptr;
    }
    return pipeline;
}

static GstFlowReturn onNewSample(GstAppSink *sink, gpointer userData)
{
    auto *target = static_cast<FrameSource *>(userData);
    GstSample *sample = gst_app_sink_pull_sample(sink);
    if (!sample)
        return GST_FLOW_OK;

    GstCaps *caps = gst_sample_get_caps(sample);
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstVideoInfo info;
    if (!caps || !buffer || !gst_video_info_from_caps(&info, caps)) {
        gst_sample_unref(sample);
        return GST_FLOW_OK;
    }

    QImage::Format fmt = QImage::Format_Invalid;
    switch (GST_VIDEO_INFO_FORMAT(&info)) {
    case GST_VIDEO_FORMAT_BGRx:
        fmt = QImage::Format_RGB32;
        break;
    case GST_VIDEO_FORMAT_RGBx:
        fmt = QImage::Format_RGBX8888;
        break;
    default:
        gst_sample_unref(sample);
        return GST_FLOW_OK;
    }

    GstVideoFrame vframe;
    if (gst_video_frame_map(&vframe, &info, buffer, GST_MAP_READ)) {
        const int width = GST_VIDEO_FRAME_WIDTH(&vframe);
        const int height = GST_VIDEO_FRAME_HEIGHT(&vframe);
        const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&vframe, 0);
        const auto *data = static_cast<const uchar *>(GST_VIDEO_FRAME_PLANE_DATA(&vframe, 0));
        if (data && width > 0 && height > 0 && stride >= width * 4) {
            // copy(): der GStreamer-Puffer wird direkt danach freigegeben
            target->pushFrame(QImage(data, width, height, stride, fmt).copy());
        }
        gst_video_frame_unmap(&vframe);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

void connectAppSink(GstElement *pipeline, const char *sinkName, FrameSource *target)
{
    if (!pipeline || !sinkName || !target)
        return;
    GstElement *sink = gst_bin_get_by_name(GST_BIN(pipeline), sinkName);
    if (!sink)
        return;
    if (!GST_IS_APP_SINK(sink)) {
        qWarning("GStreamer: Element '%s' ist kein appsink", sinkName);
        gst_object_unref(sink);
        return;
    }
    GstAppSinkCallbacks callbacks = {};
    callbacks.new_sample = onNewSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(sink), &callbacks, target, nullptr);
    gst_object_unref(sink);
}

bool hasElement(const char *factoryName)
{
    GstElementFactory *f = gst_element_factory_find(factoryName);
    if (!f)
        return false;
    gst_object_unref(f);
    return true;
}

QString audioSink()
{
    const QString env = qEnvironmentVariable("RHU_AUDIO_SINK");
    if (!env.isEmpty())
        return env;
#ifdef Q_OS_LINUX
    if (hasElement("alsasink"))
        return QStringLiteral("alsasink device=default");
#endif
    return QStringLiteral("autoaudiosink");
}

// ---- Equalizer --------------------------------------------------------------
namespace {
std::mutex g_eqMutex;
std::map<GstElement *, GstElement *> g_equalizers; // Pipeline -> eq-Element
QList<double> g_eqGains = QList<double>(10, 0.0);

void applyGains(GstElement *eq, const QList<double> &gains)
{
    for (int i = 0; i < gains.size() && i < 10; ++i) {
        const QByteArray prop = "band" + QByteArray::number(i);
        g_object_set(eq, prop.constData(), gains.at(i), nullptr);
    }
}
} // namespace

QString equalizerElement(const char *name)
{
    if (!hasElement("equalizer-10bands"))
        return QStringLiteral("identity");
    return QStringLiteral("equalizer-10bands name=%1").arg(QLatin1String(name));
}

void registerEqualizer(GstElement *pipeline, const char *name)
{
    GstElement *eq = gst_bin_get_by_name(GST_BIN(pipeline), name);
    if (!eq)
        return;
    GstElement *oldEq = nullptr;
    QList<double> gains;
    {
        std::lock_guard<std::mutex> lock(g_eqMutex);
        auto it = g_equalizers.find(pipeline);
        if (it != g_equalizers.end())
            oldEq = it->second;
        g_equalizers[pipeline] = eq; // Referenz wird in unregisterEqualizer freigegeben
        gains = g_eqGains;
        gst_object_ref(eq);
    }
    if (oldEq)
        gst_object_unref(oldEq);
    applyGains(eq, gains);
    gst_object_unref(eq);
}

void unregisterEqualizer(GstElement *pipeline)
{
    GstElement *eq = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_eqMutex);
        auto it = g_equalizers.find(pipeline);
        if (it == g_equalizers.end())
            return;
        eq = it->second;
        g_equalizers.erase(it);
    }
    gst_object_unref(eq);
}

void setEqualizerGains(const QList<double> &gains)
{
    QList<GstElement *> targets;
    {
        std::lock_guard<std::mutex> lock(g_eqMutex);
        g_eqGains = gains;
        targets.reserve(int(g_equalizers.size()));
        for (auto &entry : g_equalizers) {
            gst_object_ref(entry.second);
            targets.append(entry.second);
        }
    }
    for (GstElement *eq : targets) {
        applyGains(eq, gains);
        gst_object_unref(eq);
    }
}

} // namespace gstutil
