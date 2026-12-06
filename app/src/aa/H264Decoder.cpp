#include "aa/H264Decoder.h"

#include "video/FrameSource.h"
#include "video/GstUtil.h"

#include <QList>

#include <gst/app/gstappsrc.h>

H264Decoder::H264Decoder(FrameSource *target)
    : m_target(target)
{
}

H264Decoder::~H264Decoder()
{
    stop();
}

bool H264Decoder::start()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_pipeline)
        return true;

    struct Candidate {
        QString decoder;
        QString convert;
    };
    QList<Candidate> candidates;
    // Hardware-Decoder bevorzugen; bei Startfehler auf Software zurückfallen
    if (gstutil::hasElement("v4l2h264dec"))
        candidates.append({QStringLiteral("v4l2h264dec"), QStringLiteral("video/x-raw,format=BGRx")});
    if (gstutil::hasElement("avdec_h264"))
        candidates.append({QStringLiteral("avdec_h264 max-threads=2"),
                           QStringLiteral("videoconvert ! video/x-raw,format=RGBx")});
    candidates.append({QStringLiteral("decodebin"), QStringLiteral("videoconvert ! video/x-raw,format=RGBx")});

    for (const Candidate &c : candidates) {
        const QString desc = QStringLiteral(
            "appsrc name=src is-live=true format=time do-timestamp=true block=false "
            "caps=video/x-h264,stream-format=byte-stream ! "
            "h264parse ! %1 ! %2 ! "
            "appsink name=sink sync=false max-buffers=1 drop=true").arg(c.decoder, c.convert);

        qInfo("AA Video: Decoder %s", qPrintable(c.decoder));
        GstElement *pipeline = gstutil::parsePipeline(desc);
        if (!pipeline)
            continue;
        GstElement *appsrc = gst_bin_get_by_name(GST_BIN(pipeline), "src");
        if (!appsrc) {
            gst_object_unref(pipeline);
            continue;
        }
        gstutil::connectAppSink(pipeline, "sink", m_target);
        if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
            qWarning("AA Video: Decoder %s konnte nicht gestartet werden", qPrintable(c.decoder));
            gst_element_set_state(pipeline, GST_STATE_NULL);
            gst_object_unref(appsrc);
            gst_object_unref(pipeline);
            continue;
        }
        m_pipeline = pipeline;
        m_appsrc = appsrc;
        return true;
    }
    return false;
}

void H264Decoder::push(const uint8_t *data, size_t size, uint64_t)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_appsrc || size == 0)
        return;
    GstBuffer *buffer = gst_buffer_new_allocate(nullptr, size, nullptr);
    if (!buffer)
        return;
    gst_buffer_fill(buffer, 0, data, size);
    gst_app_src_push_buffer(GST_APP_SRC(m_appsrc), buffer); // uebernimmt den Puffer
}

int H264Decoder::decodedFrames() const
{
    return m_target ? m_target->frameCount() : 0;
}

void H264Decoder::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_pipeline)
        return;
    gst_element_set_state(m_pipeline, GST_STATE_NULL);
    if (m_appsrc)
        gst_object_unref(m_appsrc);
    gst_object_unref(m_pipeline);
    m_appsrc = nullptr;
    m_pipeline = nullptr;
    if (m_target)
        m_target->clear();
}
