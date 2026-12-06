#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <string>

#include <aasdk/Channel/Control/IControlServiceChannel.hpp>
#include <aasdk/Channel/Control/IControlServiceChannelEventHandler.hpp>
#include <aasdk/Messenger/ICryptor.hpp>
#include <aasdk/Messenger/IMessenger.hpp>
#include <aasdk/Transport/ITransport.hpp>

#include "aa/AAServices.h"

namespace rhu::aa {

struct HeadUnitInfo
{
    std::string displayName = "Ralliart";
    std::string make = "Mitsubishi";
    std::string model = "Colt Ralliart";
    std::string year = "2008";
    bool rightHandDrive = false;
};

// Eine Android-Auto-Sitzung: Steuerkanal (Version, TLS-Handshake,
// Service-Discovery, Audio-/Navigationsfokus, Ping, Abmelden).
class AAEntity : public aasdk::channel::control::IControlServiceChannelEventHandler,
                 public std::enable_shared_from_this<AAEntity>
{
public:
    using Pointer = std::shared_ptr<AAEntity>;

    struct Callbacks
    {
        std::function<void(const std::string &phone)> onConnected; // Service-Discovery erfolgt
        std::function<void()> onQuit;                               // Sitzung beendet / Fehler
    };

    AAEntity(boost::asio::io_service &io, aasdk::messenger::ICryptor::Pointer cryptor,
             aasdk::transport::ITransport::Pointer transport, aasdk::messenger::IMessenger::Pointer messenger,
             ServiceList services, HeadUnitInfo info, Callbacks callbacks);
    ~AAEntity() override;

    void start();
    void stop();

    void onVersionResponse(uint16_t major, uint16_t minor, aap_protobuf::shared::MessageStatus status) override;
    void onHandshake(const aasdk::common::DataConstBuffer &payload) override;
    void onServiceDiscoveryRequest(const aap_protobuf::service::control::message::ServiceDiscoveryRequest &request) override;
    void onAudioFocusRequest(const aap_protobuf::service::control::message::AudioFocusRequest &request) override;
    void onByeByeRequest(const aap_protobuf::service::control::message::ByeByeRequest &request) override;
    void onByeByeResponse(const aap_protobuf::service::control::message::ByeByeResponse &response) override;
    void onBatteryStatusNotification(const aap_protobuf::service::control::message::BatteryStatusNotification &n) override;
    void onNavigationFocusRequest(const aap_protobuf::service::control::message::NavFocusRequestNotification &request) override;
    void onVoiceSessionRequest(const aap_protobuf::service::control::message::VoiceSessionNotification &request) override;
    void onPingRequest(const aap_protobuf::service::control::message::PingRequest &request) override;
    void onPingResponse(const aap_protobuf::service::control::message::PingResponse &response) override;
    void onChannelError(const aasdk::error::Error &e) override;

private:
    aasdk::channel::SendPromise::Pointer promise();
    void schedulePing();
    void quit();

    Strand m_strand;
    boost::asio::deadline_timer m_pingTimer;
    aasdk::messenger::ICryptor::Pointer m_cryptor;
    aasdk::transport::ITransport::Pointer m_transport;
    aasdk::messenger::IMessenger::Pointer m_messenger;
    aasdk::channel::control::IControlServiceChannel::Pointer m_control;
    ServiceList m_services;
    HeadUnitInfo m_info;
    Callbacks m_callbacks;
    std::atomic<bool> m_stopping{false};
    std::atomic<bool> m_quitSent{false};
    bool m_handshakeDone = false;
    // letzte Antwort des Handys auf unser Lebenszeichen (Ping)
    std::chrono::steady_clock::time_point m_lastPong = std::chrono::steady_clock::now();
};

} // namespace rhu::aa
