#include "aa/PcmOutput.h"

#include "video/GstUtil.h"

#include <gst/app/gstappsrc.h>

PcmOutput::PcmOutput(int sampleRate, int channels, bool equalize)
    : m_rate(sampleRate)
    , m_channels(channels)
    , m_equalize(equalize)
{
}

PcmOutput::~PcmOutput()
{
    stop();
}

void PcmOutput::start()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_pipeline)
        return;
    // Der Ton kommt per WLAN in unregelmäßigen Paketen. Früher bekam jedes Paket
    // seine Ankunftszeit als Zeitstempel (do-timestamp) und die Ausgabe warf
    // "verspätete" Pakete weg -> Aussetzer. Jetzt: der Reihe nach abspielen
    // (sync=false), der Puffer der Soundkarte gleicht die Schübe aus.
    QString sink = gstutil::audioSink();
    if (sink.startsWith(QLatin1String("alsasink")))
        sink += QStringLiteral(" sync=false buffer-time=300000 latency-time=20000");
    const QString desc = QStringLiteral(
        "appsrc name=src is-live=false format=time do-timestamp=false block=false "
        "caps=audio/x-raw,format=S16LE,layout=interleaved,rate=%1,channels=%2 ! "
        "queue max-size-time=1000000000 max-size-buffers=0 max-size-bytes=0 leaky=downstream ! "
        "audioconvert ! %3 ! audioconvert ! audioresample ! %4")
        .arg(m_rate).arg(m_channels).arg(m_equalize ? gstutil::equalizerElement() : QStringLiteral("identity"), sink);
    m_pipeline = gstutil::parsePipeline(desc);
    if (!m_pipeline)
        return;
    m_appsrc = gst_bin_get_by_name(GST_BIN(m_pipeline), "src");
    if (!m_appsrc) {
        gst_object_unref(m_pipeline);
        m_pipeline = nullptr;
        return;
    }
    if (m_equalize)
        gstutil::registerEqualizer(m_pipeline);
    if (gst_element_set_state(m_pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        qWarning("AA Audio: PCM-Pipeline (%d Hz, %d K.) konnte nicht gestartet werden", m_rate, m_channels);
        if (m_equalize)
            gstutil::unregisterEqualizer(m_pipeline);
        gst_element_set_state(m_pipeline, GST_STATE_NULL);
        gst_object_unref(m_appsrc);
        gst_object_unref(m_pipeline);
        m_appsrc = nullptr;
        m_pipeline = nullptr;
    }
}

void PcmOutput::write(const uint8_t *data, size_t size)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_appsrc || size == 0)
        return;
    GstBuffer *buffer = gst_buffer_new_allocate(nullptr, size, nullptr);
    if (!buffer)
        return;
    gst_buffer_fill(buffer, 0, data, size);
    gst_app_src_push_buffer(GST_APP_SRC(m_appsrc), buffer);
}

void PcmOutput::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_pipeline)
        return;
    gstutil::unregisterEqualizer(m_pipeline);
    gst_element_set_state(m_pipeline, GST_STATE_NULL);
    if (m_appsrc)
        gst_object_unref(m_appsrc);
    gst_object_unref(m_pipeline);
    m_appsrc = nullptr;
    m_pipeline = nullptr;
}
