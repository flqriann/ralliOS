#pragma once

// Android-Auto-Dienste auf Basis von aasdk (opencardev, Branch "newdev").
// Aufbau angelehnt an openauto (GPLv3), reduziert auf das, was ein
// Head Unit wirklich braucht: Video, 3 Audiokanaele, Touch/Tasten, Sensoren.

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <vector>

#include <boost/asio.hpp>

// Error.hpp zuerst: IInputSourceServiceEventHandler.hpp bindet es selbst nicht ein
#include <aasdk/Error/Error.hpp>
#include <aasdk/Channel/Bluetooth/BluetoothService.hpp>
#include <aasdk/Channel/Bluetooth/IBluetoothServiceEventHandler.hpp>
#include <aasdk/Channel/InputSource/IInputSourceServiceEventHandler.hpp>
#include <aasdk/Channel/MediaSource/Audio/MicrophoneAudioChannel.hpp>
#include <aasdk/Channel/MediaSource/IMediaSourceServiceEventHandler.hpp>
#include <aasdk/Channel/InputSource/InputSourceService.hpp>
#include <aasdk/Channel/MediaSink/Audio/IAudioMediaSinkService.hpp>
#include <aasdk/Channel/MediaSink/Audio/IAudioMediaSinkServiceEventHandler.hpp>
#include <aasdk/Channel/MediaSink/Video/IVideoMediaSinkService.hpp>
#include <aasdk/Channel/MediaSink/Video/IVideoMediaSinkServiceEventHandler.hpp>
#include <aasdk/Channel/SensorSource/ISensorSourceServiceEventHandler.hpp>
#include <aasdk/Channel/SensorSource/SensorSourceService.hpp>
#include <aasdk/Messenger/ChannelId.hpp>
#include <aasdk/Messenger/IMessenger.hpp>
#include <aap_protobuf/service/control/message/ServiceDiscoveryResponse.pb.h>
#include <aap_protobuf/service/media/sink/message/VideoCodecResolutionType.pb.h>

#include "video/VideoFrameItem.h" // TouchPoint / TouchSink::Action

class H264Decoder;
class PcmOutput;

namespace rhu::aa {

using aap_protobuf::service::control::message::ServiceDiscoveryResponse;
using Strand = boost::asio::io_service::strand;

class IService
{
public:
    using Pointer = std::shared_ptr<IService>;
    virtual ~IService() = default;
    virtual void start() = 0;
    virtual void stop() = 0;
    virtual void fillFeatures(ServiceDiscoveryResponse &response) = 0;
};
using ServiceList = std::vector<IService::Pointer>;

struct VideoConfig
{
    aap_protobuf::service::media::sink::message::VideoCodecResolutionType resolution;
    int width = 800;
    int height = 480;
    int marginWidth = 0;  // Pixel, die das Handy links+rechts frei laesst
    int marginHeight = 0; // ... oben+unten
    int dpi = 140;
};

// ---- Video -----------------------------------------------------------------
class VideoService : public IService,
                     public aasdk::channel::mediasink::video::IVideoMediaSinkServiceEventHandler,
                     public std::enable_shared_from_this<VideoService>
{
public:
    VideoService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger,
                 std::shared_ptr<H264Decoder> decoder, VideoConfig config, bool initialProjected,
                 std::function<void()> onExitRequest);

    void start() override;
    void stop() override;
    void fillFeatures(ServiceDiscoveryResponse &response) override;
    void setProjected(bool projected);

    void onChannelOpenRequest(const aap_protobuf::service::control::message::ChannelOpenRequest &request) override;
    void onMediaChannelSetupRequest(const aap_protobuf::service::media::shared::message::Setup &request) override;
    void onMediaChannelStartIndication(const aap_protobuf::service::media::shared::message::Start &indication) override;
    void onMediaChannelStopIndication(const aap_protobuf::service::media::shared::message::Stop &indication) override;
    void onMediaWithTimestampIndication(aasdk::messenger::Timestamp::ValueType timestamp,
                                        const aasdk::common::DataConstBuffer &buffer) override;
    void onMediaIndication(const aasdk::common::DataConstBuffer &buffer) override;
    void onVideoFocusRequest(const aap_protobuf::service::media::video::message::VideoFocusRequestNotification &request) override;
    void onChannelError(const aasdk::error::Error &e) override;

private:
    void sendFocus(bool projected, bool unsolicited);

    Strand m_strand;
    aasdk::channel::mediasink::video::IVideoMediaSinkService::Pointer m_channel;
    std::shared_ptr<H264Decoder> m_decoder;
    VideoConfig m_config;
    std::function<void()> m_onExitRequest;
    std::atomic<bool> m_projected{false};
    bool m_setupDone = false;
    int m_frames = 0;
    int m_statsFrames = 0, m_statsDecoded = 0;
    std::chrono::steady_clock::time_point m_statsSince = std::chrono::steady_clock::now();
    int32_t m_session = -1;
};

// ---- Audio (Medien, Navigation, System) ------------------------------------
class AudioService : public IService,
                     public aasdk::channel::mediasink::audio::IAudioMediaSinkServiceEventHandler,
                     public std::enable_shared_from_this<AudioService>
{
public:
    AudioService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger,
                 aasdk::messenger::ChannelId channelId, std::shared_ptr<PcmOutput> output,
                 std::function<void(bool)> onActiveChanged = {});

    void start() override;
    void stop() override;
    void fillFeatures(ServiceDiscoveryResponse &response) override;

    void onChannelOpenRequest(const aap_protobuf::service::control::message::ChannelOpenRequest &request) override;
    void onMediaChannelSetupRequest(const aap_protobuf::service::media::shared::message::Setup &request) override;
    void onMediaChannelStartIndication(const aap_protobuf::service::media::shared::message::Start &indication) override;
    void onMediaChannelStopIndication(const aap_protobuf::service::media::shared::message::Stop &indication) override;
    void onMediaWithTimestampIndication(aasdk::messenger::Timestamp::ValueType timestamp,
                                        const aasdk::common::DataConstBuffer &buffer) override;
    void onMediaIndication(const aasdk::common::DataConstBuffer &buffer) override;
    void onChannelError(const aasdk::error::Error &e) override;

private:
    Strand m_strand;
    aasdk::channel::mediasink::audio::IAudioMediaSinkService::Pointer m_channel;
    aasdk::messenger::ChannelId m_channelId;
    std::shared_ptr<PcmOutput> m_output;
    std::function<void(bool)> m_onActiveChanged;
    int32_t m_session = -1;
};

// ---- Eingaben (Touch + Tasten) ---------------------------------------------
class InputService : public IService,
                     public aasdk::channel::inputsource::IInputSourceServiceEventHandler,
                     public std::enable_shared_from_this<InputService>
{
public:
    InputService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger, int width, int height);

    void start() override;
    void stop() override;
    void fillFeatures(ServiceDiscoveryResponse &response) override;

    void sendTouch(TouchSink::Action action, int actionIndex, const QList<TouchPoint> &points);
    void sendKey(int keycode);

    void onChannelOpenRequest(const aap_protobuf::service::control::message::ChannelOpenRequest &request) override;
    void onKeyBindingRequest(const aap_protobuf::service::media::sink::message::KeyBindingRequest &request) override;
    void onChannelError(const aasdk::error::Error &e) override;

private:
    void sendReport(const aap_protobuf::service::inputsource::message::InputReport &report);

    Strand m_strand;
    std::shared_ptr<aasdk::channel::inputsource::InputSourceService> m_channel;
    int m_width;
    int m_height;
    std::atomic<bool> m_bound{false};
};

// ---- Sensoren (Tag/Nacht, Fahrstatus) --------------------------------------
class SensorService : public IService,
                      public aasdk::channel::sensorsource::ISensorSourceServiceEventHandler,
                      public std::enable_shared_from_this<SensorService>
{
public:
    SensorService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger, bool night);

    void start() override;
    void stop() override;
    void fillFeatures(ServiceDiscoveryResponse &response) override;
    void setNight(bool night);

    void onChannelOpenRequest(const aap_protobuf::service::control::message::ChannelOpenRequest &request) override;
    void onSensorStartRequest(const aap_protobuf::service::sensorsource::message::SensorRequest &request) override;
    void onChannelError(const aasdk::error::Error &e) override;

private:
    void sendNight();
    void sendDrivingStatus();

    Strand m_strand;
    std::shared_ptr<aasdk::channel::sensorsource::SensorSourceService> m_channel;
    std::atomic<bool> m_night;
    std::atomic<bool> m_nightRequested{false};
};

// ---- Bluetooth --------------------------------------------------------------
// Kabelloses AA prueft die Bluetooth-Adresse des Autos (muss zum gekoppelten
// Geraet passen) - ohne diesen Kanal trennt das Handy nach der Dienstabfrage.
class BluetoothAAService : public IService,
                           public aasdk::channel::bluetooth::IBluetoothServiceEventHandler,
                           public std::enable_shared_from_this<BluetoothAAService>
{
public:
    BluetoothAAService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger);

    void start() override;
    void stop() override;
    void fillFeatures(ServiceDiscoveryResponse &response) override;

    void onChannelOpenRequest(const aap_protobuf::service::control::message::ChannelOpenRequest &request) override;
    void onBluetoothPairingRequest(const aap_protobuf::service::bluetooth::message::BluetoothPairingRequest &request) override;
    void onBluetoothAuthenticationResult(const aap_protobuf::service::bluetooth::message::BluetoothAuthenticationResult &request) override;
    void onChannelError(const aasdk::error::Error &e) override;

private:
    Strand m_strand;
    std::shared_ptr<aasdk::channel::bluetooth::BluetoothService> m_channel;
};

// ---- Mikrofon ---------------------------------------------------------------
// Am Pi gibt es kein Mikrofon. Der Kanal wird trotzdem angeboten (das Handy
// erwartet ihn), liefert aber keine Daten.
class MicrophoneService : public IService,
                          public aasdk::channel::mediasource::IMediaSourceServiceEventHandler,
                          public std::enable_shared_from_this<MicrophoneService>
{
public:
    MicrophoneService(boost::asio::io_service &io, aasdk::messenger::IMessenger::Pointer messenger);

    void start() override;
    void stop() override;
    void fillFeatures(ServiceDiscoveryResponse &response) override;

    void onChannelOpenRequest(const aap_protobuf::service::control::message::ChannelOpenRequest &request) override;
    void onMediaChannelSetupRequest(const aap_protobuf::service::media::shared::message::Setup &request) override;
    void onMediaSourceOpenRequest(const aap_protobuf::service::media::source::message::MicrophoneRequest &request) override;
    void onMediaChannelAckIndication(const aap_protobuf::service::media::source::message::Ack &indication) override;
    void onChannelError(const aasdk::error::Error &e) override;

private:
    Strand m_strand;
    std::shared_ptr<aasdk::channel::mediasource::MediaSourceService> m_channel;
};

// Liste der unterstuetzten Tasten (AA-Keycodes)
const std::vector<int> &supportedKeycodes();

} // namespace rhu::aa
