#include "bluetooth/BtAudioPlayer.h"

#include "video/GstUtil.h"

#include <thread>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusVariant>

namespace {
const QString kBlueAlsa = QStringLiteral("org.bluealsa");
const QString kPcmIf = QStringLiteral("org.bluealsa.PCM1");

// bluealsa "Volume": Kanal 1 im oberen Byte, Bit 7 = stumm, Bits 0..6 = 0..127
int volumeToLevel(uint v)
{
    const uint ch = (v >> 8) & 0xff;
    return (ch & 0x80) ? 0 : int(ch & 0x7f);
}
} // namespace

BtAudioPlayer::BtAudioPlayer(QObject *parent)
    : QObject(parent)
{
    m_busTimer.setInterval(500);
    connect(&m_busTimer, &QTimer::timeout, this, &BtAudioPlayer::pollBus);
}

BtAudioPlayer::~BtAudioPlayer()
{
    unwatchPcm();
    stop();
    {
        std::lock_guard<std::mutex> lock(m_teardownMutex);
        m_teardownQuit = true;
    }
    m_teardownCv.notify_all();
    if (m_teardownThread.joinable())
        m_teardownThread.join();
}

void BtAudioPlayer::setStream(const QString &address, bool active)
{
    m_active = active;
    if (active) {
        if (address == m_address && m_pipeline)
            return;
        stop();
        m_retries = 0;
        start(address);
    } else if (address == m_address) {
        // Pause: beenden (im Hintergrund, siehe stop()); bei Play neu öffnen
        stop();
        unwatchPcm();
        m_address.clear();
    }
}

void BtAudioPlayer::start(const QString &address)
{
    m_address = address;
    QString sink = gstutil::audioSink();
    if (sink.startsWith(QLatin1String("alsasink")))
        sink += QStringLiteral(" buffer-time=300000 latency-time=20000");   // Puffer gegen Aussetzer
    const QString desc = QStringLiteral(
        "alsasrc device=\"bluealsa:DEV=%1,PROFILE=a2dp\" buffer-time=300000 ! queue max-size-time=500000000 ! "
        "audioconvert ! audioresample ! %2 ! audioconvert ! %3")
        .arg(address, gstutil::equalizerElement(), sink);
    GstElement *pipeline = gstutil::parsePipeline(desc);
    if (!pipeline) {
        scheduleRetry(address);
        return;
    }
    gstutil::registerEqualizer(pipeline);
    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        qWarning("BT-Audio: Pipeline konnte nicht gestartet werden");
        gstutil::unregisterEqualizer(pipeline);
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
        scheduleRetry(address);
        return;
    }
    m_pipeline = pipeline;
    m_busTimer.start();
    watchPcm(address);
}

void BtAudioPlayer::scheduleRetry(const QString &address)
{
    if (m_active && ++m_retries <= 12) {
        QTimer::singleShot(500, this, [this, address] {
            if (m_active && !m_pipeline && m_address == address)
                start(address);
        });
    }
}

void BtAudioPlayer::watchPcm(const QString &address)
{
    // /org/bluealsa/hci0/dev_XX_XX_XX_XX_XX_XX/a2dpsnk/source
    const QString path = QStringLiteral("/org/bluealsa/hci0/dev_") + QString(address).replace(QLatin1Char(':'), QLatin1Char('_'))
                         + QStringLiteral("/a2dpsnk/source");
    if (path != m_pcmPath) {
        unwatchPcm();
        m_pcmPath = path;
        m_lastLevel = -1;
        QDBusConnection::systemBus().connect(kBlueAlsa, m_pcmPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                             QStringLiteral("PropertiesChanged"), this,
                                             SLOT(onPcmPropertiesChanged(QString,QVariantMap,QStringList)));
    }
    // Beim Verbinden gilt die Lautstärke des Radios -> Handy-Regler darauf setzen
    if (m_carVolume >= 0)
        sendLevel(qRound(m_carVolume * 127 / 100.0));
}

void BtAudioPlayer::unwatchPcm()
{
    if (m_pcmPath.isEmpty())
        return;
    QDBusConnection::systemBus().disconnect(kBlueAlsa, m_pcmPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                            QStringLiteral("PropertiesChanged"), this,
                                            SLOT(onPcmPropertiesChanged(QString,QVariantMap,QStringList)));
    m_pcmPath.clear();
    m_lastLevel = -1;
}

void BtAudioPlayer::onPcmPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
{
    if (iface != kPcmIf || !changed.contains(QStringLiteral("Volume")))
        return;
    const int level = volumeToLevel(changed.value(QStringLiteral("Volume")).toUInt());
    if (level == m_lastLevel)
        return;   // unser eigener Wert kommt zurück
    m_lastLevel = level;
    const int percent = qRound(level * 100 / 127.0);
    m_carVolume = percent;
    qInfo("Lautstärke: Handy %d/127 -> Radio %d %%", level, percent);
    emit phoneVolumeChanged(percent);
}

void BtAudioPlayer::setCarVolume(int percent)
{
    m_carVolume = qBound(0, percent, 100);
    if (m_pcmPath.isEmpty())   // noch kein Handy gespielt
        return;
    sendLevel(qRound(m_carVolume * 127 / 100.0));
}

void BtAudioPlayer::sendLevel(int level)
{
    if (level == m_lastLevel || m_pcmPath.isEmpty())
        return;
    m_lastLevel = level;
    qInfo("Lautstärke: Radio -> Handy %d/127", level);
    const uint v = (uint(level) << 8) | uint(level);
    QDBusMessage set = QDBusMessage::createMethodCall(kBlueAlsa, m_pcmPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                      QStringLiteral("Set"));
    set << kPcmIf << QStringLiteral("Volume") << QVariant::fromValue(QDBusVariant(QVariant::fromValue<quint16>(quint16(v))));
    QDBusConnection::systemBus().asyncCall(set);
}

void BtAudioPlayer::teardownWorker()
{
    for (;;) {
        GstElement *pipeline = nullptr;
        {
            std::unique_lock<std::mutex> lock(m_teardownMutex);
            m_teardownCv.wait(lock, [this] { return m_teardownQuit || !m_teardownQueue.empty(); });
            if (m_teardownQueue.empty()) {
                if (m_teardownQuit)
                    break;
                continue;
            }
            pipeline = static_cast<GstElement *>(m_teardownQueue.front());
            m_teardownQueue.pop_front();
        }
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
    }
}

void BtAudioPlayer::stop()
{
    m_busTimer.stop();
    if (!m_pipeline)
        return;
    auto *pipeline = static_cast<GstElement *>(m_pipeline);
    gstutil::unregisterEqualizer(pipeline);
    m_pipeline = nullptr;
    // Abbauen serialisiert in einem einzelnen Hintergrund-Thread (im Destruktor
    // per join() beendet), damit GST_STATE_NULL weder die UI blockiert noch
    // abgekoppelte Threads ansammelt.
    {
        std::lock_guard<std::mutex> lock(m_teardownMutex);
        if (!m_teardownThread.joinable())
            m_teardownThread = std::thread(&BtAudioPlayer::teardownWorker, this);
        m_teardownQueue.push_back(pipeline);
    }
    m_teardownCv.notify_one();
}

void BtAudioPlayer::pollBus()
{
    if (!m_pipeline)
        return;
    GstBus *bus = gst_element_get_bus(static_cast<GstElement *>(m_pipeline));
    bool failed = false;
    while (GstMessage *msg = gst_bus_pop_filtered(bus, GstMessageType(GST_MESSAGE_ERROR | GST_MESSAGE_EOS))) {
        if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
            GError *err = nullptr;
            gst_message_parse_error(msg, &err, nullptr);
            qWarning("BT-Audio: %s", err ? err->message : "?");
            if (err)
                g_error_free(err);
        }
        failed = true;
        gst_message_unref(msg);
    }
    gst_object_unref(bus);

    // Der PCM ist evtl. erst kurz nach dem Transport bereit -> einige Neuversuche
    if (failed) {
        const QString address = m_address;
        stop();
        // (auch, wenn der alte Strom den PCM nach einer Pause noch kurz belegt)
        scheduleRetry(address);
    }
}
