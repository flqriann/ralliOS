#include "aa/AAEntity.h"

#include <chrono>
#include <type_traits>

#include <aasdk/Channel/Control/ControlServiceChannel.hpp>
#include <aap_protobuf/service/control/message/AudioFocusRequestType.pb.h>
#include <aap_protobuf/service/control/message/AudioFocusStateType.pb.h>
#include <aap_protobuf/service/control/message/DriverPosition.pb.h>
#include <aap_protobuf/service/control/message/NavFocusType.pb.h>

namespace ctrl = aap_protobuf::service::control::message;
using aap_protobuf::shared::MessageStatus;

namespace rhu::aa {

AAEntity::AAEntity(boost::asio::io_service &io, aasdk::messenger::ICryptor::Pointer cryptor,
                   aasdk::transport::ITransport::Pointer transport, aasdk::messenger::IMessenger::Pointer messenger,
                   ServiceList services, HeadUnitInfo info, Callbacks callbacks)
    : m_strand(io)
    , m_pingTimer(io)
    , m_cryptor(std::move(cryptor))
    , m_transport(std::move(transport))
    , m_messenger(std::move(messenger))
    , m_control(std::make_shared<aasdk::channel::control::ControlServiceChannel>(m_strand, m_messenger))
    , m_services(std::move(services))
    , m_info(std::move(info))
    , m_callbacks(std::move(callbacks))
{
}

AAEntity::~AAEntity()
{
    // Erst alle Referenzen auflösen, die m_cryptor nutzen könnten, dann SSL/BIO freigeben
    m_services.clear();
    m_control.reset();
    m_messenger.reset();
    m_transport.reset();
    if (m_cryptor) {
        try {
            m_cryptor->deinit();
        } catch (...) {
        }
    }
}

aasdk::channel::SendPromise::Pointer AAEntity::promise()
{
    auto p = aasdk::channel::SendPromise::defer(m_strand);
    p->then([] {}, [self = shared_from_this()](const aasdk::error::Error &e) { self->onChannelError(e); });
    return p;
}

void AAEntity::start()
{
    m_strand.dispatch([this, self = shared_from_this()] {
        for (auto &service : m_services)
            service->start();
        m_control->sendVersionRequest(promise());
        m_control->receive(self);
    });
}

void AAEntity::stop()
{
    if (m_stopping.exchange(true))
        return;
    m_strand.dispatch([this, self = shared_from_this()] {
        boost::system::error_code ec;
        m_pingTimer.cancel(ec);
        auto tornDown = std::make_shared<bool>(false);
        auto teardown = [this, self, tornDown] {
            if (*tornDown)
                return;
            *tornDown = true;
            boost::system::error_code ignored;
            m_pingTimer.cancel(ignored);
            try {
                for (auto &service : m_services)
                    service->stop();
                m_messenger->stop();
                m_transport->stop();
            } catch (...) {
            }
        };
        if (m_handshakeDone) {
            try {
                ctrl::ByeByeRequest request;
                using Reason = std::decay_t<decltype(request.reason())>;
                request.set_reason(static_cast<Reason>(1)); // BYEBYE_REASON_USER_SELECTION
                auto p = aasdk::channel::SendPromise::defer(m_strand);
                p->then([teardown] { teardown(); }, [teardown](const aasdk::error::Error &) { teardown(); });
                m_control->sendShutdownRequest(request, std::move(p));
                m_pingTimer.expires_from_now(boost::posix_time::milliseconds(150));
                m_pingTimer.async_wait(m_strand.wrap([teardown](const boost::system::error_code &) { teardown(); }));
                return;
            } catch (...) {
            }
        }
        teardown();
    });
}

void AAEntity::onVersionResponse(uint16_t major, uint16_t minor, MessageStatus status)
{
    if (status != MessageStatus::STATUS_SUCCESS) {
        qWarning("AA: Versionsabfrage fehlgeschlagen (%u.%u, Status %d)", major, minor, int(status));
        quit();
        return;
    }
    qInfo("AA: Protokoll %u.%u, starte Verschlüsselung", major, minor);
    try {
        m_cryptor->doHandshake();
        m_control->sendHandshake(m_cryptor->readHandshakeBuffer(), promise());
        m_control->receive(shared_from_this());
    } catch (const aasdk::error::Error &e) {
        onChannelError(e);
    }
}

void AAEntity::onHandshake(const aasdk::common::DataConstBuffer &payload)
{
    try {
        m_cryptor->writeHandshakeBuffer(payload);
        if (!m_cryptor->doHandshake()) {
            m_control->sendHandshake(m_cryptor->readHandshakeBuffer(), promise());
        } else {
            m_handshakeDone = true;
            qInfo("AA: Verschlüsselung steht");
            ctrl::AuthResponse auth;
            auth.set_status(MessageStatus::STATUS_SUCCESS);
            m_control->sendAuthComplete(auth, promise());
        }
        m_control->receive(shared_from_this());
    } catch (const aasdk::error::Error &e) {
        onChannelError(e);
    }
}

void AAEntity::onServiceDiscoveryRequest(const ctrl::ServiceDiscoveryRequest &request)
{
    qInfo("AA: Dienstabfrage von '%s'", request.device_name().c_str());
    ctrl::ServiceDiscoveryResponse response;
    response.mutable_channels()->Reserve(32);
    response.set_driver_position(m_info.rightHandDrive ? ctrl::DRIVER_POSITION_RIGHT : ctrl::DRIVER_POSITION_LEFT);
    response.set_display_name(m_info.displayName);
    response.set_probe_for_support(false);

    auto *ping = response.mutable_connection_configuration()->mutable_ping_configuration();
    ping->set_tracked_ping_count(5);
    ping->set_timeout_ms(3000);
    ping->set_interval_ms(1000);
    ping->set_high_latency_threshold_ms(200);

    auto *hu = response.mutable_headunit_info();
    hu->set_make(m_info.make);
    hu->set_model(m_info.model);
    hu->set_year(m_info.year);
    hu->set_vehicle_id("RALLIART-HU-0001");
    hu->set_head_unit_make("Ralliart");
    hu->set_head_unit_model("Ralliart HU");
    hu->set_head_unit_software_build("1");
    hu->set_head_unit_software_version(RHU_VERSION);

    for (auto &service : m_services)
        service->fillFeatures(response);

    m_control->sendServiceDiscoveryResponse(response, promise());
    m_control->receive(shared_from_this());

    m_lastPong = std::chrono::steady_clock::now();
    schedulePing();
    if (m_callbacks.onConnected)
        m_callbacks.onConnected(request.device_name());
}

void AAEntity::onAudioFocusRequest(const ctrl::AudioFocusRequest &request)
{
    // Das Handy bekommt immer den Fokus; lokale Quellen pausiert die UI selbst.
    qInfo("AA: Audiofokus angefragt (%d)", int(request.audio_focus_type()));
    ctrl::AudioFocusNotification response;
    response.set_focus_state(request.audio_focus_type() == ctrl::AUDIO_FOCUS_RELEASE ? ctrl::AUDIO_FOCUS_STATE_LOSS
                                                                                     : ctrl::AUDIO_FOCUS_STATE_GAIN);
    m_control->sendAudioFocusResponse(response, promise());
    m_control->receive(shared_from_this());
}

void AAEntity::onNavigationFocusRequest(const ctrl::NavFocusRequestNotification &)
{
    ctrl::NavFocusNotification response;
    response.set_focus_type(ctrl::NAV_FOCUS_PROJECTED);
    m_control->sendNavigationFocusResponse(response, promise());
    m_control->receive(shared_from_this());
}

void AAEntity::onByeByeRequest(const ctrl::ByeByeRequest &request)
{
    qInfo("AA: Handy beendet die Sitzung (Grund %d)", int(request.reason()));
    ctrl::ByeByeResponse response;
    auto p = aasdk::channel::SendPromise::defer(m_strand);
    p->then([self = shared_from_this()] { self->quit(); },
            [self = shared_from_this()](const aasdk::error::Error &e) { self->onChannelError(e); });
    m_control->sendShutdownResponse(response, std::move(p));
}

void AAEntity::onByeByeResponse(const ctrl::ByeByeResponse &)
{
    quit();
}

void AAEntity::onBatteryStatusNotification(const ctrl::BatteryStatusNotification &)
{
    m_control->receive(shared_from_this());
}

void AAEntity::onVoiceSessionRequest(const ctrl::VoiceSessionNotification &)
{
    m_control->receive(shared_from_this());
}

void AAEntity::onPingRequest(const ctrl::PingRequest &request)
{
    m_lastPong = std::chrono::steady_clock::now();   // Handy lebt
    ctrl::PingResponse response;
    response.set_timestamp(request.timestamp());
    m_control->sendPingResponse(response, promise());
    m_control->receive(shared_from_this());
}

void AAEntity::onPingResponse(const ctrl::PingResponse &)
{
    m_lastPong = std::chrono::steady_clock::now();
    m_control->receive(shared_from_this());
}

void AAEntity::schedulePing()
{
    m_pingTimer.expires_from_now(boost::posix_time::milliseconds(1000));
    m_pingTimer.async_wait(m_strand.wrap([this, self = shared_from_this()](const boost::system::error_code &ec) {
        if (ec || m_stopping)
            return;
        // Handy antwortet nicht mehr (WLAN weg, Android Auto beendet)? Ohne diese
        // Prüfung merkt die App das erst, wenn TCP aufgibt – das dauert Minuten.
        if (std::chrono::steady_clock::now() - m_lastPong > std::chrono::seconds(6)) {
            qInfo("AA: Handy antwortet nicht mehr - Sitzung beendet");
            quit();
            return;
        }
        ctrl::PingRequest request;
        request.set_timestamp(std::chrono::duration_cast<std::chrono::microseconds>(
                                  std::chrono::steady_clock::now().time_since_epoch()).count());
        m_control->sendPingRequest(request, promise());
        schedulePing();
    }));
}

void AAEntity::onChannelError(const aasdk::error::Error &e)
{
    if (e.getCode() == aasdk::error::ErrorCode::OPERATION_ABORTED || m_stopping)
        return;
    qWarning("AA Steuerkanal: %s", e.what());
    quit();
}

void AAEntity::quit()
{
    if (m_quitSent.exchange(true))
        return;
    if (m_callbacks.onQuit)
        m_callbacks.onQuit();
}

} // namespace rhu::aa
