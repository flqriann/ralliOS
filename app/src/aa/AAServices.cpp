#include "aa/AAServices.h"

#include "aa/H264Decoder.h"
#include "aa/PcmOutput.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <aasdk/Channel/MediaSink/Audio/Channel/GuidanceAudioChannel.hpp>
#include <aasdk/Channel/MediaSink/Audio/Channel/MediaAudioChannel.hpp>
#include <aasdk/Channel/MediaSink/Audio/Channel/SystemAudioChannel.hpp>
#include <aasdk/Channel/MediaSink/Video/Channel/VideoChannel.hpp>
#include <aasdk/Channel/Promise.hpp>
#include <aap_protobuf/service/inputsource/message/PointerAction.pb.h>
#include <aap_protobuf/service/inputsource/message/TouchScreenType.pb.h>
#include <aap_protobuf/service/media/shared/message/MediaCodecType.pb.h>
#include <aap_protobuf/service/media/sink/message/AudioStreamType.pb.h>
#include <aap_protobuf/service/media/sink/message/KeyCode.pb.h>
#include <aap_protobuf/service/media/sink/message/VideoFrameRateType.pb.h>
#include <aap_protobuf/service/media/video/message/VideoFocusMode.pb.h>
#include <aap_protobuf/service/sensorsource/message/DrivingStatus.pb.h>
#include <aap_protobuf/service/sensorsource/message/SensorType.pb.h>
#include <aap_protobuf/service/bluetooth/message/BluetoothPairingMethod.pb.h>
#include <aap_protobuf/service/bluetooth/message/BluetoothPairingResponse.pb.h>
#include <aap_protobuf/service/media/source/message/MicrophoneResponse.pb.h>

namespace ctrl = aap_protobuf::service::control::message;
namespace media = aap_protobuf::service::media::shared::message;
namespace sink = aap_protobuf::service::media::sink::message;
namespace video = aap_protobuf::service::media::video::message;
namespace input = aap_protobuf::service::inputsource::message;
namespace sensor = aap_protobuf::service::sensorsource::message;
using aap_protobuf::shared::MessageStatus;

namespace rhu::aa {

namespace {
// Fehler beim Senden nur protokollieren; Verbindungsabbrueche behandelt AAEntity
template <typename Self>
aasdk::channel::SendPromise::Pointer sendPromise(Strand &strand, std::shared_ptr<Self> self)
{
    auto promise = aasdk::channel::SendPromise::defer(strand);
    promise->then([] {}, [self](const aasdk::error::Error &e) { self->onChannelError(e); });
    return promise;
}

template <typename Channel, typename Self>
void openChannel(Strand &strand, Channel &channel, std::shared_ptr<Self> self, bool ok = true)
{
    ctrl::ChannelOpenResponse response;
    response.set_status(ok ? MessageStatus::STATUS_SUCCESS : MessageStatus::STATUS_INTERNAL_ERROR);
    channel->sendChannelOpenResponse(response, sendPromise(strand, self));
    channel->receive(self);
}

// Zeitstempel für Eingaben: Nanosekunden seit 1970 (wie openauto). Mit
// Mikrosekunden wirken die Ereignisse für Android uralt und werden verworfen.
int64_t inputTimestamp()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::system_clock::now().time_since_epoch()).count();
}
} // namespace

const std::vector<int> &supportedKeycodes()
{
    static const std::vector<int> codes = {
        sink::KEYCODE_HOME,       sink::KEYCODE_BACK,       sink::KEYCODE_SEARCH,
        sink::KEYCODE_MEDIA_PLAY_PAUSE, sink::KEYCODE_MEDIA_NEXT, sink::KEYCODE_MEDIA_PREVIOUS,
    };
    return codes;
}

// ============================================================================
// VideoService
// ============================================================================
VideoService::VideoService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger,
                           std::shared_ptr<H264Decoder> decoder, VideoConfig config, bool initialProjected,
                           std::function<void()> onExitRequest)
    : m_strand(io)
    , m_channel(std::make_shared<aasdk::channel::mediasink::video::channel::VideoChannel>(m_strand, std::move(messenger)))
    , m_decoder(std::move(decoder))
    , m_config(config)
    , m_onExitRequest(std::move(onExitRequest))
    , m_projected(initialProjected)
{
}

void VideoService::start()
{
    m_strand.dispatch([this, self = shared_from_this()] { m_channel->receive(self); });
}

void VideoService::stop()
{
    m_strand.dispatch([this, self = shared_from_this()] {
        m_setupDone = false;
        if (m_decoder)
            m_decoder->stop();
    });
}

void VideoService::fillFeatures(ServiceDiscoveryResponse &response)
{
    auto *service = response.add_channels();
    service->set_id(static_cast<uint32_t>(m_channel->getId()));
    auto *videoSink = service->mutable_media_sink_service();
    videoSink->set_available_type(media::MEDIA_CODEC_VIDEO_H264_BP);
    videoSink->set_available_while_in_call(true);
    auto *config = videoSink->add_video_configs();
    config->set_codec_resolution(m_config.resolution);
    config->set_frame_rate(sink::VIDEO_FPS_30);
    config->set_width_margin(m_config.marginWidth);
    config->set_height_margin(m_config.marginHeight);
    config->set_density(m_config.dpi);
}

void VideoService::onChannelOpenRequest(const ctrl::ChannelOpenRequest &)
{
    qInfo("AA Video: Kanal geöffnet");
    openChannel(m_strand, m_channel, shared_from_this(), m_decoder && m_decoder->start());
}

void VideoService::onMediaChannelSetupRequest(const media::Setup &)
{
    qInfo("AA Video: Einrichtung, sende Fokus (%s)", m_projected.load() ? "projiziert" : "nativ");
    media::Config response;
    response.set_status(media::Config::STATUS_READY);
    response.set_max_unacked(1);
    response.add_configuration_indices(0);
    auto promise = aasdk::channel::SendPromise::defer(m_strand);
    promise->then([this, self = shared_from_this()] {
                      m_setupDone = true;
                      sendFocus(m_projected.load(), true);
                  },
                  [self = shared_from_this()](const aasdk::error::Error &e) { self->onChannelError(e); });
    m_channel->sendChannelSetupResponse(response, std::move(promise));
    m_channel->receive(shared_from_this());
}

void VideoService::onMediaChannelStartIndication(const media::Start &indication)
{
    m_session = indication.session_id();
    qInfo("AA Video: Start (Sitzung %d)", int(m_session));
    m_frames = 0;
    m_statsFrames = 0;
    m_statsDecoded = m_decoder ? m_decoder->decodedFrames() : 0;
    m_statsSince = std::chrono::steady_clock::now();
    m_channel->receive(shared_from_this());
}

void VideoService::onMediaChannelStopIndication(const media::Stop &)
{
    m_channel->receive(shared_from_this());
}

void VideoService::onMediaWithTimestampIndication(aasdk::messenger::Timestamp::ValueType timestamp,
                                                  const aasdk::common::DataConstBuffer &buffer)
{
    ++m_frames;
    if (m_frames == 1)
        qInfo("AA Video: erstes Bild empfangen");
    const auto now = std::chrono::steady_clock::now();
    if (now - m_statsSince >= std::chrono::seconds(10)) {
        const double secs = std::chrono::duration<double>(now - m_statsSince).count();
        const int decoded = m_decoder ? m_decoder->decodedFrames() : 0;
        if (m_frames > 1)
            qInfo("AA Video: %.1f Bilder/s empfangen, %.1f/s dekodiert",
                  (m_frames - m_statsFrames) / secs, (decoded - m_statsDecoded) / secs);
        m_statsSince = now;
        m_statsFrames = m_frames;
        m_statsDecoded = decoded;
    }
    if (m_decoder)
        m_decoder->push(buffer.cdata, buffer.size, timestamp);

    aap_protobuf::service::media::source::message::Ack ack;
    ack.set_session_id(m_session);
    ack.set_ack(1);
    m_channel->sendMediaAckIndication(ack, sendPromise(m_strand, shared_from_this()));
    m_channel->receive(shared_from_this());
}

void VideoService::onMediaIndication(const aasdk::common::DataConstBuffer &buffer)
{
    onMediaWithTimestampIndication(0, buffer);
}

void VideoService::onVideoFocusRequest(const video::VideoFocusRequestNotification &request)
{
    qInfo("AA Video: Fokus angefragt (%d)", int(request.mode()));
    // "Zurück zum Fahrzeug" in der AA-Oberflaeche
    if (request.mode() == video::VIDEO_FOCUS_NATIVE) {
        m_projected = false;
        if (m_onExitRequest)
            m_onExitRequest();
        sendFocus(false, false);
    } else {
        sendFocus(m_projected.load(), false);
    }
    m_channel->receive(shared_from_this());
}

void VideoService::setProjected(bool projected)
{
    m_projected = projected;
    m_strand.dispatch([this, self = shared_from_this(), projected] {
        if (m_setupDone)
            sendFocus(projected, true);
    });
}

void VideoService::sendFocus(bool projected, bool unsolicited)
{
    video::VideoFocusNotification focus;
    focus.set_focus(projected ? video::VIDEO_FOCUS_PROJECTED : video::VIDEO_FOCUS_NATIVE);
    focus.set_unsolicited(unsolicited);
    m_channel->sendVideoFocusIndication(focus, sendPromise(m_strand, shared_from_this()));
}

void VideoService::onChannelError(const aasdk::error::Error &e)
{
    if (e.getCode() != aasdk::error::ErrorCode::OPERATION_ABORTED)
        qWarning("AA Video: %s", e.what());
}

// ============================================================================
// AudioService
// ============================================================================
AudioService::AudioService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger,
                           aasdk::messenger::ChannelId channelId, std::shared_ptr<PcmOutput> output,
                           std::function<void(bool)> onActiveChanged)
    : m_strand(io)
    , m_channelId(channelId)
    , m_output(std::move(output))
    , m_onActiveChanged(std::move(onActiveChanged))
{
    using namespace aasdk::channel::mediasink::audio::channel;
    switch (channelId) {
    case aasdk::messenger::ChannelId::MEDIA_SINK_MEDIA_AUDIO:
        m_channel = std::make_shared<MediaAudioChannel>(m_strand, std::move(messenger));
        break;
    case aasdk::messenger::ChannelId::MEDIA_SINK_GUIDANCE_AUDIO:
        m_channel = std::make_shared<GuidanceAudioChannel>(m_strand, std::move(messenger));
        break;
    default:
        m_channel = std::make_shared<SystemAudioChannel>(m_strand, std::move(messenger));
        break;
    }
}

void AudioService::start()
{
    m_strand.dispatch([this, self = shared_from_this()] { m_channel->receive(self); });
}

void AudioService::stop()
{
    m_strand.dispatch([this, self = shared_from_this()] {
        if (m_output)
            m_output->stop();
        if (m_onActiveChanged)
            m_onActiveChanged(false);
    });
}

void AudioService::fillFeatures(ServiceDiscoveryResponse &response)
{
    auto *service = response.add_channels();
    service->set_id(static_cast<uint32_t>(m_channel->getId()));
    auto *audioSink = service->mutable_media_sink_service();
    audioSink->set_available_type(media::MEDIA_CODEC_AUDIO_PCM);
    switch (m_channelId) {
    case aasdk::messenger::ChannelId::MEDIA_SINK_MEDIA_AUDIO:
        audioSink->set_audio_type(sink::AUDIO_STREAM_MEDIA);
        break;
    case aasdk::messenger::ChannelId::MEDIA_SINK_GUIDANCE_AUDIO:
        audioSink->set_audio_type(sink::AUDIO_STREAM_GUIDANCE);
        break;
    default:
        audioSink->set_audio_type(sink::AUDIO_STREAM_SYSTEM_AUDIO);
        break;
    }
    audioSink->set_available_while_in_call(true);
    auto *config = audioSink->add_audio_configs();
    config->set_sampling_rate(m_output->sampleRate());
    config->set_number_of_bits(16);
    config->set_number_of_channels(m_output->channels());
}

void AudioService::onChannelOpenRequest(const ctrl::ChannelOpenRequest &)
{
    openChannel(m_strand, m_channel, shared_from_this());
}

void AudioService::onMediaChannelSetupRequest(const media::Setup &)
{
    media::Config response;
    response.set_status(media::Config::STATUS_READY);
    response.set_max_unacked(1);
    response.add_configuration_indices(0);
    m_channel->sendChannelSetupResponse(response, sendPromise(m_strand, shared_from_this()));
    m_channel->receive(shared_from_this());
}

void AudioService::onMediaChannelStartIndication(const media::Start &indication)
{
    m_session = indication.session_id();
    if (m_output)
        m_output->start();
    if (m_onActiveChanged)
        m_onActiveChanged(true);
    m_channel->receive(shared_from_this());
}

void AudioService::onMediaChannelStopIndication(const media::Stop &)
{
    m_session = -1;
    if (m_output)
        m_output->stop();
    if (m_onActiveChanged)
        m_onActiveChanged(false);
    m_channel->receive(shared_from_this());
}

void AudioService::onMediaWithTimestampIndication(aasdk::messenger::Timestamp::ValueType,
                                                  const aasdk::common::DataConstBuffer &buffer)
{
    if (m_output)
        m_output->write(buffer.cdata, buffer.size);

    aap_protobuf::service::media::source::message::Ack ack;
    ack.set_session_id(m_session);
    ack.set_ack(1);
    m_channel->sendMediaAckIndication(ack, sendPromise(m_strand, shared_from_this()));
    m_channel->receive(shared_from_this());
}

void AudioService::onMediaIndication(const aasdk::common::DataConstBuffer &buffer)
{
    onMediaWithTimestampIndication(0, buffer);
}

void AudioService::onChannelError(const aasdk::error::Error &e)
{
    if (e.getCode() != aasdk::error::ErrorCode::OPERATION_ABORTED)
        qWarning("AA Audio: %s", e.what());
}

// ============================================================================
// InputService
// ============================================================================
InputService::InputService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger,
                           int width, int height)
    : m_strand(io)
    , m_channel(std::make_shared<aasdk::channel::inputsource::InputSourceService>(m_strand, std::move(messenger)))
    , m_width(width)
    , m_height(height)
{
}

void InputService::start()
{
    m_strand.dispatch([this, self = shared_from_this()] { m_channel->receive(self); });
}

void InputService::stop()
{
    m_bound = false;
}

void InputService::fillFeatures(ServiceDiscoveryResponse &response)
{
    auto *service = response.add_channels();
    service->set_id(static_cast<uint32_t>(m_channel->getId()));
    auto *inputChannel = service->mutable_input_source_service();
    for (int code : supportedKeycodes())
        inputChannel->add_keycodes_supported(code);
    auto *touch = inputChannel->add_touchscreen();
    touch->set_width(m_width);
    touch->set_height(m_height);
    touch->set_type(input::CAPACITIVE);
}

void InputService::onChannelOpenRequest(const ctrl::ChannelOpenRequest &)
{
    openChannel(m_strand, m_channel, shared_from_this());
}

void InputService::onKeyBindingRequest(const sink::KeyBindingRequest &request)
{
    MessageStatus status = MessageStatus::STATUS_SUCCESS;
    const auto &supported = supportedKeycodes();
    for (int i = 0; i < request.keycodes_size(); ++i) {
        if (std::find(supported.begin(), supported.end(), request.keycodes(i)) == supported.end()) {
            status = MessageStatus::STATUS_KEYCODE_NOT_BOUND;
            break;
        }
    }
    sink::KeyBindingResponse response;
    response.set_status(status);
    m_bound = true;
    m_channel->sendKeyBindingResponse(response, sendPromise(m_strand, shared_from_this()));
    m_channel->receive(shared_from_this());
}

void InputService::sendTouch(TouchSink::Action action, int actionIndex, const QList<TouchPoint> &points)
{
    if (!m_bound.load() || m_width <= 0 || m_height <= 0 || points.isEmpty())
        return;
    input::InputReport report;
    report.set_timestamp(inputTimestamp());
    auto *touch = report.mutable_touch_event();
    switch (action) {
    case TouchSink::Down: touch->set_action(input::ACTION_DOWN); break;
    case TouchSink::Up: touch->set_action(input::ACTION_UP); break;
    case TouchSink::Move: touch->set_action(input::ACTION_MOVED); break;
    case TouchSink::PointerDown: touch->set_action(input::ACTION_POINTER_DOWN); break;
    case TouchSink::PointerUp: touch->set_action(input::ACTION_POINTER_UP); break;
    }
    const int safeIndex = qBound(0, actionIndex, int(points.size()) - 1);
    touch->set_action_index(uint32_t(safeIndex));
    if (action == TouchSink::Down)
        qInfo("AA Touch: %d,%d (Fläche %dx%d)", points.first().x, points.first().y, m_width, m_height);
    for (const TouchPoint &p : points) {
        auto *pointer = touch->add_pointer_data();
        pointer->set_x(uint32_t(qBound(0, p.x, m_width - 1)));
        pointer->set_y(uint32_t(qBound(0, p.y, m_height - 1)));
        pointer->set_pointer_id(uint32_t(qMax(0, p.id)));
    }
    sendReport(report);
}

void InputService::sendKey(int keycode)
{
    if (!m_bound.load())
        return;
    for (bool down : {true, false}) {
        input::InputReport report;
        report.set_timestamp(inputTimestamp());
        auto *key = report.mutable_key_event()->add_keys();
        key->set_keycode(uint32_t(keycode));
        key->set_down(down);
        key->set_metastate(0);
        key->set_longpress(false);
        sendReport(report);
    }
}

void InputService::sendReport(const input::InputReport &report)
{
    m_strand.dispatch([this, self = shared_from_this(), report] {
        m_channel->sendInputReport(report, sendPromise(m_strand, self));
    });
}

void InputService::onChannelError(const aasdk::error::Error &e)
{
    if (e.getCode() != aasdk::error::ErrorCode::OPERATION_ABORTED)
        qWarning("AA Input: %s", e.what());
}

// ============================================================================
// SensorService
// ============================================================================
SensorService::SensorService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger, bool night)
    : m_strand(io)
    , m_channel(std::make_shared<aasdk::channel::sensorsource::SensorSourceService>(m_strand, std::move(messenger)))
    , m_night(night)
{
}

void SensorService::start()
{
    m_strand.dispatch([this, self = shared_from_this()] { m_channel->receive(self); });
}

void SensorService::stop() {}

void SensorService::fillFeatures(ServiceDiscoveryResponse &response)
{
    auto *service = response.add_channels();
    service->set_id(static_cast<uint32_t>(m_channel->getId()));
    auto *sensors = service->mutable_sensor_source_service();
    sensors->add_sensors()->set_sensor_type(sensor::SENSOR_DRIVING_STATUS_DATA);
    sensors->add_sensors()->set_sensor_type(sensor::SENSOR_NIGHT_MODE);
}

void SensorService::onChannelOpenRequest(const ctrl::ChannelOpenRequest &)
{
    openChannel(m_strand, m_channel, shared_from_this());
}

void SensorService::onSensorStartRequest(const sensor::SensorRequest &request)
{
    sensor::SensorStartResponseMessage response;
    response.set_status(MessageStatus::STATUS_SUCCESS);

    auto promise = aasdk::channel::SendPromise::defer(m_strand);
    const auto type = request.type();
    promise->then(
        [this, self = shared_from_this(), type] {
            if (type == sensor::SENSOR_DRIVING_STATUS_DATA)
                sendDrivingStatus();
            else if (type == sensor::SENSOR_NIGHT_MODE) {
                m_nightRequested = true;
                sendNight();
            }
        },
        [self = shared_from_this()](const aasdk::error::Error &e) { self->onChannelError(e); });
    m_channel->sendSensorStartResponse(response, std::move(promise));
    m_channel->receive(shared_from_this());
}

void SensorService::setNight(bool night)
{
    if (m_night.exchange(night) == night)
        return;
    m_strand.dispatch([this, self = shared_from_this()] {
        if (m_nightRequested)
            sendNight();
    });
}

void SensorService::sendNight()
{
    sensor::SensorBatch batch;
    batch.add_night_mode_data()->set_night_mode(m_night.load());
    m_channel->sendSensorEventIndication(batch, sendPromise(m_strand, shared_from_this()));
}

void SensorService::sendDrivingStatus()
{
    // Keine Einschraenkungen (Tastatur etc. auch während der Fahrt).
    sensor::SensorBatch batch;
    batch.add_driving_status_data()->set_status(sensor::DRIVE_STATUS_UNRESTRICTED);
    m_channel->sendSensorEventIndication(batch, sendPromise(m_strand, shared_from_this()));
}

void SensorService::onChannelError(const aasdk::error::Error &e)
{
    if (e.getCode() != aasdk::error::ErrorCode::OPERATION_ABORTED)
        qWarning("AA Sensor: %s", e.what());
}

// ============================================================================
// BluetoothAAService
// ============================================================================
namespace {
// Adresse des Bluetooth-Controllers hci0 (HCIGETDEVINFO; sysfs hat sie nicht)
std::string localBluetoothAddress()
{
    const int sock = ::socket(31 /*AF_BLUETOOTH*/, SOCK_RAW | SOCK_CLOEXEC, 1 /*BTPROTO_HCI*/);
    if (sock < 0)
        return {};
    // struct hci_dev_info: dev_id(2) name[8] bdaddr[6] ... – Puffer groß genug für die ganze Struktur
    unsigned char info[256] = {};
    std::string address;
    if (::ioctl(sock, _IOR('H', 211, int), info) == 0) {
        char buf[18];
        std::snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
                      info[15], info[14], info[13], info[12], info[11], info[10]);
        address = buf;
    }
    ::close(sock);
    return address;
}
} // namespace

BluetoothAAService::BluetoothAAService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger)
    : m_strand(io)
    , m_channel(std::make_shared<aasdk::channel::bluetooth::BluetoothService>(m_strand, std::move(messenger)))
{
}

void BluetoothAAService::start()
{
    m_strand.dispatch([this, self = shared_from_this()] { m_channel->receive(self); });
}

void BluetoothAAService::stop() {}

void BluetoothAAService::fillFeatures(ServiceDiscoveryResponse &response)
{
    const std::string address = localBluetoothAddress();
    if (address.empty())
        return;
    auto *service = response.add_channels();
    service->set_id(static_cast<uint32_t>(m_channel->getId()));
    auto *bt = service->mutable_bluetooth_service();
    bt->set_car_address(address);
    bt->add_supported_pairing_methods(aap_protobuf::service::bluetooth::message::BLUETOOTH_PAIRING_NUMERIC_COMPARISON);
    bt->add_supported_pairing_methods(aap_protobuf::service::bluetooth::message::BLUETOOTH_PAIRING_PIN);
    qInfo("AA Bluetooth: Adresse %s", address.c_str());
}

void BluetoothAAService::onChannelOpenRequest(const ctrl::ChannelOpenRequest &)
{
    openChannel(m_strand, m_channel, shared_from_this());
}

void BluetoothAAService::onBluetoothPairingRequest(const aap_protobuf::service::bluetooth::message::BluetoothPairingRequest &request)
{
    // Das Handy ist schon per Bluetooth gekoppelt (sonst gaebe es kein kabelloses AA)
    qInfo("AA Bluetooth: Kopplungsanfrage von %s", request.phone_address().c_str());
    aap_protobuf::service::bluetooth::message::BluetoothPairingResponse response;
    response.set_status(MessageStatus::STATUS_SUCCESS);
    response.set_already_paired(true);
    m_channel->sendBluetoothPairingResponse(response, sendPromise(m_strand, shared_from_this()));
    m_channel->receive(shared_from_this());
}

void BluetoothAAService::onBluetoothAuthenticationResult(const aap_protobuf::service::bluetooth::message::BluetoothAuthenticationResult &)
{
    m_channel->receive(shared_from_this());
}

void BluetoothAAService::onChannelError(const aasdk::error::Error &e)
{
    if (e.getCode() != aasdk::error::ErrorCode::OPERATION_ABORTED)
        qWarning("AA Bluetooth: %s", e.what());
}

// ============================================================================
// MicrophoneService
// ============================================================================
MicrophoneService::MicrophoneService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger)
    : m_strand(io)
    , m_channel(std::make_shared<aasdk::channel::mediasource::audio::MicrophoneAudioChannel>(m_strand, std::move(messenger)))
{
}

void MicrophoneService::start()
{
    m_strand.dispatch([this, self = shared_from_this()] { m_channel->receive(self); });
}

void MicrophoneService::stop() {}

void MicrophoneService::fillFeatures(ServiceDiscoveryResponse &response)
{
    auto *service = response.add_channels();
    service->set_id(static_cast<uint32_t>(m_channel->getId()));
    auto *source = service->mutable_media_source_service();
    source->set_available_type(media::MEDIA_CODEC_AUDIO_PCM);
    auto *config = source->mutable_audio_config();
    config->set_sampling_rate(16000);
    config->set_number_of_bits(16);
    config->set_number_of_channels(1);
}

void MicrophoneService::onChannelOpenRequest(const ctrl::ChannelOpenRequest &)
{
    openChannel(m_strand, m_channel, shared_from_this());
}

void MicrophoneService::onMediaChannelSetupRequest(const media::Setup &)
{
    media::Config response;
    response.set_status(media::Config::STATUS_READY);
    response.set_max_unacked(1);
    response.add_configuration_indices(0);
    m_channel->sendChannelSetupResponse(response, sendPromise(m_strand, shared_from_this()));
    m_channel->receive(shared_from_this());
}

void MicrophoneService::onMediaSourceOpenRequest(const aap_protobuf::service::media::source::message::MicrophoneRequest &request)
{
    qInfo("AA Mikrofon: %s angefragt (kein Mikrofon am Pi)", request.open() ? "Oeffnen" : "Schliessen");
    aap_protobuf::service::media::source::message::MicrophoneResponse response;
    response.set_status(request.open() ? MessageStatus::STATUS_INTERNAL_ERROR : MessageStatus::STATUS_SUCCESS);
    response.set_session_id(0);
    m_channel->sendMicrophoneOpenResponse(response, sendPromise(m_strand, shared_from_this()));
    m_channel->receive(shared_from_this());
}

void MicrophoneService::onMediaChannelAckIndication(const aap_protobuf::service::media::source::message::Ack &)
{
    m_channel->receive(shared_from_this());
}

void MicrophoneService::onChannelError(const aasdk::error::Error &e)
{
    if (e.getCode() != aasdk::error::ErrorCode::OPERATION_ABORTED)
        qWarning("AA Mikrofon: %s", e.what());
}

} // namespace rhu::aa
