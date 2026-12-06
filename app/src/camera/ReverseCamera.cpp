#include "camera/ReverseCamera.h"

#include "core/AppSettings.h"

#include <QFile>
#include <QPainter>
#include <QRegularExpression>

#ifdef RHU_HAVE_GSTREAMER
#include "video/GstUtil.h"
#endif

ReverseCamera::ReverseCamera(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    connect(&m_testTimer, &QTimer::timeout, this, &ReverseCamera::pushTestFrame);
    m_busTimer.setInterval(500);
    connect(&m_busTimer, &QTimer::timeout, this, &ReverseCamera::pollBus);
}

ReverseCamera::~ReverseCamera()
{
    stop();
}

void ReverseCamera::start()
{
    if (m_pipeline || m_testTimer.isActive())
        return;
    m_error.clear();
#ifdef RHU_HAVE_GSTREAMER
    static const QRegularExpression validDevice(QStringLiteral(R"(^/dev/video[0-9]+$)"));
    const QString device = m_settings->cameraDevice;
    if (!validDevice.match(device).hasMatch()) {
        m_error = tr("Ungültiges Kameragerät: %1").arg(device);
        emit runningChanged();
        return;
    }
    if (!QFile::exists(device)) {
        m_error = tr("Keine Kamera an %1").arg(device);
        emit runningChanged();
        return;
    }
    // decodebin deckt MJPEG- und YUYV-Kameras ab; 640x480 genügt für die Anzeige.
    // Analoge Kameras über USB-Grabber brauchen die passende Videonorm (PAL/NTSC).
    QString normArg;
    const QString norm = m_settings->cameraNorm;
    if (norm == QLatin1String("PAL") || norm == QLatin1String("NTSC")) {
        normArg = QStringLiteral(" norm=") + norm;
    } else if (norm != QLatin1String("auto")) {
        m_error = tr("Ungültige Kameranorm: %1").arg(norm);
        emit runningChanged();
        return;
    }
    const QString desc = QStringLiteral(
        "v4l2src device=%1%2 ! decodebin ! videoconvert ! videoscale ! "
        "video/x-raw,format=RGBx,width=640,height=480 ! "
        "appsink name=sink sync=false max-buffers=1 drop=true").arg(device, normArg);
    GstElement *pipeline = gstutil::parsePipeline(desc);
    if (!pipeline) {
        m_error = tr("Kamera-Pipeline fehlgeschlagen");
        emit runningChanged();
        return;
    }
    gstutil::connectAppSink(pipeline, "sink", &m_frames);
    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
        m_error = tr("Kamera konnte nicht gestartet werden");
        emit runningChanged();
        return;
    }
    m_pipeline = pipeline;
    m_busTimer.start();
#else
    // Desktop ohne GStreamer: bewegtes Testbild (prüft die Anzeige-Kette)
    m_testFrame = 0;
    m_testTimer.start(33);
#endif
    emit runningChanged();
}

void ReverseCamera::pollBus()
{
#ifdef RHU_HAVE_GSTREAMER
    if (!m_pipeline)
        return;
    auto *pipeline = static_cast<GstElement *>(m_pipeline);
    GstBus *bus = gst_element_get_bus(pipeline);
    if (!bus)
        return;
    while (GstMessage *msg = gst_bus_pop_filtered(bus, GstMessageType(GST_MESSAGE_ERROR | GST_MESSAGE_EOS))) {
        QString errText;
        if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
            GError *err = nullptr;
            gchar *dbg = nullptr;
            gst_message_parse_error(msg, &err, &dbg);
            qWarning("Kamera GStreamer-Fehler: %s (%s)", err ? err->message : "", dbg ? dbg : "");
            errText = tr("Kamerafehler: %1").arg(err ? QString::fromUtf8(err->message) : tr("Unbekannt"));
            if (err)
                g_error_free(err);
            g_free(dbg);
        } else {
            qWarning("Kamera: Stream beendet (EOS)");
            errText = tr("Kamerasignal verloren");
        }
        gst_message_unref(msg);
        gst_object_unref(bus);
        m_error = errText;
        stop();
        return;
    }
    gst_object_unref(bus);
#endif
}

void ReverseCamera::pushTestFrame()
{
    QImage img(640, 480, QImage::Format_RGBX8888);
    img.fill(QColor(30, 32, 36));
    QPainter p(&img);
    const int x = (m_testFrame * 8) % img.width();
    p.fillRect(x, 0, 60, img.height(), QColor(227, 0, 27));
    p.setPen(Qt::white);
    p.setFont(QFont(QStringLiteral("Inter"), 28));
    p.drawText(img.rect(), Qt::AlignCenter, QStringLiteral("Testbild %1").arg(m_testFrame++));
    p.end();
    m_frames.pushFrame(img);
}

void ReverseCamera::stop()
{
    if (m_testTimer.isActive()) {
        m_testTimer.stop();
        m_frames.clear();
        emit runningChanged();
    }
#ifdef RHU_HAVE_GSTREAMER
    m_busTimer.stop();
    if (m_pipeline) {
        auto *pipeline = static_cast<GstElement *>(m_pipeline);
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
        m_pipeline = nullptr;
        m_frames.clear();
        emit runningChanged();
    }
#endif
}
