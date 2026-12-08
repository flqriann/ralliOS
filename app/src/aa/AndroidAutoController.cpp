#include "aa/AndroidAutoController.h"

#include "aa/AAEntity.h"
#include "aa/AAServices.h"
#include "aa/H264Decoder.h"
#include "aa/PcmOutput.h"
#include "core/AppSettings.h"
#ifdef RHU_HAVE_WIRELESS_AA
#include "aa/WirelessBootstrap.h"
#endif

#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QScreen>
#include <QTimer>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include <libusb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <aasdk/Messenger/Cryptor.hpp>
#include <aasdk/Messenger/MessageInStream.hpp>
#include <aasdk/Messenger/MessageOutStream.hpp>
#include <aasdk/Messenger/Messenger.hpp>
#include <aasdk/TCP/TCPEndpoint.hpp>
#include <aasdk/TCP/TCPWrapper.hpp>
#include <aasdk/Transport/SSLWrapper.hpp>
#include <aasdk/Transport/TCPTransport.hpp>
#include <aasdk/Transport/USBTransport.hpp>
#include <aasdk/USB/AOAPDevice.hpp>
#include <aasdk/USB/AccessoryModeQueryChainFactory.hpp>
#include <aasdk/USB/AccessoryModeQueryFactory.hpp>
#include <aasdk/USB/ConnectedAccessoriesEnumerator.hpp>
#include <aasdk/USB/USBHub.hpp>
#include <aasdk/USB/USBWrapper.hpp>

using namespace rhu::aa;
namespace sinkmsg = aap_protobuf::service::media::sink::message;

namespace {
constexpr quint16 kWirelessPort = 5288;

boost::asio::ip::address readWirelessBindAddress()
{
    QString ipStr = QStringLiteral("192.168.50.1");
    QFile f(QStringLiteral("/run/ralliart/wifi-ap.env"));
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (line.startsWith("IP=")) {
                const QString val = QString::fromUtf8(line.mid(3)).trimmed();
                if (!val.isEmpty())
                    ipStr = val;
                break;
            }
        }
    }
    boost::system::error_code ec;
    auto addr = boost::asio::ip::make_address(ipStr.toStdString(), ec);
    if (ec || addr.is_unspecified())
        return boost::asio::ip::address_v4::loopback();
    return addr;
}

VideoConfig makeVideoConfig(const QString &resolution, int dpi, QSize screen)
{
    VideoConfig cfg;
    if (resolution == QLatin1String("1920x1080")) {
        cfg.resolution = sinkmsg::VIDEO_1920x1080;
        cfg.width = 1920;
        cfg.height = 1080;
    } else if (resolution == QLatin1String("800x480")) {
        cfg.resolution = sinkmsg::VIDEO_800x480;
        cfg.width = 800;
        cfg.height = 480;
    } else {
        cfg.resolution = sinkmsg::VIDEO_1280x720;
        cfg.width = 1280;
        cfg.height = 720;
    }
    cfg.dpi = dpi;

    // Ränder so waehlen, dass der genutzte Bereich exakt das Seitenverhaeltnis
    // des Displays hat (z. B. 1024x600) -> keine Verzerrung, keine schwarzen Balken.
    if (screen.isValid() && screen.height() > 0) {
        const double screenAspect = double(screen.width()) / screen.height();
        const double videoAspect = double(cfg.width) / cfg.height;
        if (screenAspect < videoAspect)
            cfg.marginWidth = cfg.width - int(cfg.height * screenAspect + 0.5);
        else
            cfg.marginHeight = cfg.height - int(cfg.width / screenAspect + 0.5);
    }
    return cfg;
}
} // namespace

struct AndroidAutoController::Private
{
    explicit Private(AndroidAutoController *q, AppSettings *settings, FrameSource *frames)
        : q(q)
        , settings(settings)
        , frames(frames)
        , io(std::make_unique<boost::asio::io_service>())
        , strand(std::make_unique<Strand>(*io))
    {
    }

    AndroidAutoController *q;
    AppSettings *settings;
    FrameSource *frames;
    std::unique_ptr<boost::asio::io_service> io;
    std::unique_ptr<boost::asio::io_service::work> work;
    std::vector<std::thread> threads;
    std::unique_ptr<Strand> strand;

    libusb_context *usbContext = nullptr;
    std::unique_ptr<aasdk::usb::USBWrapper> usbWrapper;
    std::unique_ptr<aasdk::usb::AccessoryModeQueryFactory> queryFactory;
    std::unique_ptr<aasdk::usb::AccessoryModeQueryChainFactory> queryChainFactory;
    aasdk::usb::IUSBHub::Pointer usbHub;
    aasdk::usb::IConnectedAccessoriesEnumerator::Pointer enumerator;
    std::unique_ptr<boost::asio::deadline_timer> usbRetryTimer;
    bool usbWaiting = false;
    aasdk::tcp::TCPWrapper tcpWrapper;
    std::unique_ptr<boost::asio::ip::tcp::acceptor> acceptor;

    AAEntity::Pointer entity;
    std::shared_ptr<VideoService> video;
    std::shared_ptr<InputService> input;
    std::shared_ptr<SensorService> sensor;
    std::shared_ptr<H264Decoder> sessionDecoder;
    std::shared_ptr<PcmOutput> sessionMediaOut;
    std::shared_ptr<PcmOutput> sessionGuidanceOut;
    std::shared_ptr<PcmOutput> sessionSystemOut;
    std::atomic<uint64_t> currentSessionId{0};
    VideoConfig videoConfig;
    std::atomic<bool> night{false};
    std::atomic<bool> projectionVisible{false};
    std::atomic<bool> rightHandDrive{false};
    std::atomic<bool> autoStartAndroidAuto{true};
    std::atomic<bool> shuttingDown{false};
    int wirelessRetryAttempts = 0;
    std::mutex serviceMutex; // schuetzt video/input/sensor gegen Zugriffe aus dem GUI-Thread

    bool init();
    void shutdown();
    void waitForUsb();
    void scheduleUsbRetry();
    void enumerateUsb();
    void acceptTcp();
    void onUsbDevice(aasdk::usb::DeviceHandle handle);
    void createEntity(aasdk::transport::ITransport::Pointer transport, bool wireless);
    void onEntityQuit(uint64_t expectedSession = 0);
};

bool AndroidAutoController::Private::init()
{
    if (libusb_init(&usbContext) != 0) {
        q->postState(Unavailable, tr("libusb konnte nicht initialisiert werden"));
        return false;
    }
    usbWrapper = std::make_unique<aasdk::usb::USBWrapper>(usbContext);
    queryFactory = std::make_unique<aasdk::usb::AccessoryModeQueryFactory>(*usbWrapper, *io);
    queryChainFactory = std::make_unique<aasdk::usb::AccessoryModeQueryChainFactory>(*usbWrapper, *io, *queryFactory);
    usbHub = std::make_shared<aasdk::usb::USBHub>(*usbWrapper, *io, *queryChainFactory);
    enumerator = std::make_shared<aasdk::usb::ConnectedAccessoriesEnumerator>(*usbWrapper, *io, *queryChainFactory);
    usbRetryTimer = std::make_unique<boost::asio::deadline_timer>(*io);

    work = std::make_unique<boost::asio::io_service::work>(*io);
    for (int i = 0; i < 2; ++i) {
        threads.emplace_back([this] {
            timeval timeout{1, 0};
            while (!io->stopped())
                libusb_handle_events_timeout_completed(usbContext, &timeout, nullptr);
        });
    }
    for (int i = 0; i < 3; ++i)
        threads.emplace_back([this] { io->run(); });

    const auto bindAddr = readWirelessBindAddress();
    auto tryBind = [&](const boost::asio::ip::address &addr) -> bool {
        try {
            const boost::asio::ip::tcp::endpoint ep(addr, kWirelessPort);
            auto acc = std::make_unique<boost::asio::ip::tcp::acceptor>(*io);
            acc->open(ep.protocol());
            acc->set_option(boost::asio::socket_base::reuse_address(true));
#ifdef IP_FREEBIND
            // S08ralliart startet vor S60wifiap -> 192.168.50.1 darf schon gebunden werden,
            // bevor wlan0 seine IP bekommen hat (bleibt trotzdem strikt auf diese IP begrenzt).
            const int one = 1;
            ::setsockopt(acc->native_handle(), IPPROTO_IP, IP_FREEBIND, &one, sizeof(one));
#endif
            acc->bind(ep);
            acc->listen();
            acceptor = std::move(acc);
            qInfo("AA: TCP-Server auf %s:%u", addr.to_string().c_str(), kWirelessPort);
            return true;
        } catch (const std::exception &e) {
            qWarning("AA: TCP-Port %s:%u nicht verfügbar: %s", addr.to_string().c_str(), kWirelessPort, e.what());
            return false;
        }
    };
    if (!tryBind(bindAddr) && bindAddr != boost::asio::ip::address_v4::loopback())
        tryBind(boost::asio::ip::address_v4::loopback());

    strand->dispatch([this] {
        waitForUsb();
        enumerateUsb();
        if (acceptor)
            acceptTcp();
    });
    q->postState(Waiting, tr("Handy per USB anschließen"));
    return true;
}

void AndroidAutoController::Private::shutdown()
{
    shuttingDown = true;
    if (strand) {
        strand->dispatch([this] {
            if (entity)
                entity->stop();
            if (usbHub)
                usbHub->cancel();
            if (enumerator)
                enumerator->cancel();
            if (usbRetryTimer) {
                boost::system::error_code ec;
                usbRetryTimer->cancel(ec);
            }
            if (acceptor) {
                boost::system::error_code ec;
                acceptor->close(ec);
            }
        });
    }
    // kurz warten, damit die Sitzung sauber "ByeBye" senden kann
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    work.reset();
    if (io)
        io->stop();
    for (auto &t : threads)
        if (t.joinable())
            t.join();
    threads.clear();

    // Alle Objekte, die libusb-Handles oder Asio-Handler halten, VOR libusb_exit() freigeben
    {
        std::lock_guard<std::mutex> lock(serviceMutex);
        video.reset();
        input.reset();
        sensor.reset();
    }
    entity.reset();
    if (sessionDecoder) {
        sessionDecoder->stop();
        sessionDecoder.reset();
    }
    if (sessionMediaOut) {
        sessionMediaOut->stop();
        sessionMediaOut.reset();
    }
    if (sessionGuidanceOut) {
        sessionGuidanceOut->stop();
        sessionGuidanceOut.reset();
    }
    if (sessionSystemOut) {
        sessionSystemOut->stop();
        sessionSystemOut.reset();
    }
    acceptor.reset();
    usbRetryTimer.reset();
    enumerator.reset();
    usbHub.reset();
    queryChainFactory.reset();
    queryFactory.reset();
    strand.reset();
    io.reset();
    usbWrapper.reset();
    if (usbContext) {
        libusb_exit(usbContext);
        usbContext = nullptr;
    }
}

void AndroidAutoController::Private::waitForUsb()
{
    if (shuttingDown || usbWaiting || !usbHub)
        return;
    usbWaiting = true;
    auto promise = aasdk::usb::IUSBHub::Promise::defer(*strand);
    promise->then(
        [this](aasdk::usb::DeviceHandle handle) {
            usbWaiting = false;
            onUsbDevice(std::move(handle));
        },
        [this](const aasdk::error::Error &e) {
            usbWaiting = false;
            if (shuttingDown || e.getCode() == aasdk::error::ErrorCode::OPERATION_ABORTED)
                return;
            qWarning("AA USB: %s", e.what());
            scheduleUsbRetry();
        });
    usbHub->start(std::move(promise));
}

void AndroidAutoController::Private::scheduleUsbRetry()
{
    if (shuttingDown || !usbRetryTimer)
        return;
    usbRetryTimer->expires_from_now(boost::posix_time::milliseconds(1000));
    usbRetryTimer->async_wait(strand->wrap([this](const boost::system::error_code &ec) {
        if (ec || shuttingDown || entity)
            return;
        waitForUsb();
    }));
}

void AndroidAutoController::Private::enumerateUsb()
{
    // Bereits beim Start eingesteckte Handys in den Accessory-Modus schalten
    auto promise = aasdk::usb::IConnectedAccessoriesEnumerator::Promise::defer(*strand);
    promise->then([](bool) {}, [](const aasdk::error::Error &) {});
    enumerator->enumerate(std::move(promise));
}

void AndroidAutoController::Private::acceptTcp()
{
    if (shuttingDown || !acceptor)
        return;
    auto socket = std::make_shared<boost::asio::ip::tcp::socket>(*io);
    acceptor->async_accept(*socket, strand->wrap([this, socket](const boost::system::error_code &ec) {
        if (ec || shuttingDown)
            return;
        boost::system::error_code epErr;
        const auto remote = socket->remote_endpoint(epErr);
        qInfo("AA: TCP-Verbindung von %s%s", epErr ? "?" : remote.address().to_string().c_str(),
              entity ? " (abgewiesen, Sitzung läuft)" : "");
        if (!entity) {
            try {
                boost::system::error_code ignored;
                socket->set_option(boost::asio::ip::tcp::no_delay(true), ignored);
                auto endpoint = std::make_shared<aasdk::tcp::TCPEndpoint>(tcpWrapper, socket);
                createEntity(std::make_shared<aasdk::transport::TCPTransport>(*io, std::move(endpoint)), true);
            } catch (const std::exception &e) {
                qWarning("AA: TCP-Sitzung konnte nicht gestartet werden: %s", e.what());
            }
        }
        acceptTcp();
    }));
}

void AndroidAutoController::Private::onUsbDevice(aasdk::usb::DeviceHandle handle)
{
    if (entity || shuttingDown)
        return;
    try {
        auto aoap = aasdk::usb::AOAPDevice::create(*usbWrapper, *io, std::move(handle));
        createEntity(std::make_shared<aasdk::transport::USBTransport>(*io, std::move(aoap)), false);
    } catch (const std::exception &e) {
        qWarning("AA: USB-Gerät konnte nicht geöffnet werden: %s", e.what());
        scheduleUsbRetry();
    }
}

void AndroidAutoController::Private::createEntity(aasdk::transport::ITransport::Pointer transport, bool wireless)
{
    const uint64_t sid = ++currentSessionId;
    auto cryptor = std::make_shared<aasdk::messenger::Cryptor>(std::make_shared<aasdk::transport::SSLWrapper>());
    cryptor->init();
    auto messenger = std::make_shared<aasdk::messenger::Messenger>(
        *io, std::make_shared<aasdk::messenger::MessageInStream>(*io, transport, cryptor),
        std::make_shared<aasdk::messenger::MessageOutStream>(*io, transport, cryptor));

    sessionDecoder = std::make_shared<H264Decoder>(frames);
    sessionMediaOut = std::make_shared<PcmOutput>(48000, 2, true);
    sessionGuidanceOut = std::make_shared<PcmOutput>(16000, 1);
    sessionSystemOut = std::make_shared<PcmOutput>(16000, 1);

    const bool initialProjected = projectionVisible.load() || autoStartAndroidAuto.load();
    ServiceList services;
    {
        std::lock_guard<std::mutex> lock(serviceMutex);
        video = std::make_shared<VideoService>(*io, messenger, sessionDecoder, videoConfig, initialProjected,
                                               [this, sid] {
                                                   if (currentSessionId.load() == sid)
                                                       q->postExitRequest();
                                               });
        // Touch-Fläche = sichtbarer Bereich ohne die Ränder, die das Handy frei lässt
        // (Koordinaten werden in sendTouch entsprechend verschoben)
        input = std::make_shared<InputService>(*io, messenger, videoConfig.width - videoConfig.marginWidth,
                                               videoConfig.height - videoConfig.marginHeight);
        sensor = std::make_shared<SensorService>(*io, messenger, night.load());
        services = {video, input, sensor};
    }
    services.push_back(std::make_shared<AudioService>(
        *io, messenger, aasdk::messenger::ChannelId::MEDIA_SINK_MEDIA_AUDIO, sessionMediaOut,
        [this, sid](bool active) {
            if (currentSessionId.load() == sid)
                q->postMediaPlaying(active);
        }));
    services.push_back(std::make_shared<AudioService>(
        *io, messenger, aasdk::messenger::ChannelId::MEDIA_SINK_GUIDANCE_AUDIO, sessionGuidanceOut));
    services.push_back(std::make_shared<AudioService>(
        *io, messenger, aasdk::messenger::ChannelId::MEDIA_SINK_SYSTEM_AUDIO, sessionSystemOut));
    services.push_back(std::make_shared<MicrophoneService>(*io, messenger));
    if (wireless)
        services.push_back(std::make_shared<BluetoothAAService>(*io, messenger));

    HeadUnitInfo info;
    info.rightHandDrive = rightHandDrive.load();

    AAEntity::Callbacks callbacks;
    callbacks.onConnected = [this, wireless, sid](const std::string &phone) {
        if (currentSessionId.load() == sid)
            q->postState(Running, tr("Verbunden"), QString::fromStdString(phone), wireless);
    };
    callbacks.onQuit = [this, sid] { strand->dispatch([this, sid] { onEntityQuit(sid); }); };

    entity = std::make_shared<AAEntity>(*io, std::move(cryptor), std::move(transport), std::move(messenger),
                                        std::move(services), info, std::move(callbacks));
    entity->start();
    q->postState(Connecting, wireless ? tr("Verbinde drahtlos …") : tr("Verbinde per USB …"), QString(), wireless);
}

void AndroidAutoController::Private::onEntityQuit(uint64_t expectedSession)
{
    if (expectedSession != 0 && expectedSession != currentSessionId.load())
        return;
    if (!entity && expectedSession == 0)
        return;
    ++currentSessionId;
    qInfo("AA: Sitzung beendet");
    if (entity) {
        entity->stop();
        entity.reset();
    }
    {
        std::lock_guard<std::mutex> lock(serviceMutex);
        video.reset();
        input.reset();
        sensor.reset();
    }
    // Pipelines der beendeten Sitzung sofort schließen, bevor eine neue Sitzung starten kann
    if (sessionDecoder) {
        sessionDecoder->stop();
        sessionDecoder.reset();
    }
    if (sessionMediaOut) {
        sessionMediaOut->stop();
        sessionMediaOut.reset();
    }
    if (sessionGuidanceOut) {
        sessionGuidanceOut->stop();
        sessionGuidanceOut.reset();
    }
    if (sessionSystemOut) {
        sessionSystemOut->stop();
        sessionSystemOut.reset();
    }
    q->postMediaPlaying(false);
    if (shuttingDown)
        return;
    q->postState(Waiting, tr("Handy per USB anschließen"));
    waitForUsb();
}

// ============================================================================

AndroidAutoController::AndroidAutoController(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , d(std::make_unique<Private>(this, settings, &m_frames))
    , m_settings(settings)
{
    const QScreen *screen = QGuiApplication::primaryScreen();
    // Android Auto bekommt den Bildschirm ohne die untere Leiste (bleibt sichtbar,
    // siehe Main.qml: AndroidAutoPage endet über BottomBar). Höhe der Leiste +
    // Abstände = kBarReserve.
    constexpr int kBarReserve = 96;
    QSize area = screen ? screen->size() : QSize();
    if (area.isValid())
        area.setHeight(area.height() - kBarReserve);
    d->videoConfig = makeVideoConfig(settings->aaResolution, settings->aaDpi, area);
    const VideoConfig &c = d->videoConfig;
    m_frames.setCrop(QRectF(double(c.marginWidth) / 2 / c.width, double(c.marginHeight) / 2 / c.height,
                            double(c.width - c.marginWidth) / c.width, double(c.height - c.marginHeight) / c.height));

    d->rightHandDrive = settings->rightHandDrive;
    d->autoStartAndroidAuto = settings->autoStartAndroidAuto;
    connect(settings, &AppSettings::changed, this, [this] {
        d->rightHandDrive = m_settings->rightHandDrive;
        d->autoStartAndroidAuto = m_settings->autoStartAndroidAuto;
    });

    // Progressiver Start: libusb, Worker-Threads und Wireless-Bootstrap erst nach
    // dem ersten gerenderten UI-Frame hochfahren (schnellerer Start der Oberfläche).
    QTimer::singleShot(350, this, [this] {
        if (d->shuttingDown || !d->init())
            return;
#ifdef RHU_HAVE_WIRELESS_AA
        if (m_settings->aaWireless) {
            auto *wireless = new WirelessBootstrap(kWirelessPort, this);
            m_bootstrap = wireless;
            wireless->setDeviceFilter([this](const QString &device) { return !m_wirelessFilter || m_wirelessFilter(device); });
            connect(wireless, &WirelessBootstrap::deviceStarted, this, [this](const QString &device) {
                m_wirelessDevice = device;
            });
            connect(wireless, &WirelessBootstrap::statusChanged, this, [this](const QString &text) {
                if (m_state == Waiting)
                    postState(Waiting, text);
            });
            // BlueZ startet evtl. erst nach der UI -> einige Versuche
            if (!wireless->start()) {
                auto *retry = new QTimer(this);
                retry->setInterval(2000);
                connect(retry, &QTimer::timeout, this, [this, wireless, retry] {
                    if (wireless->start() || ++d->wirelessRetryAttempts > 15)
                        retry->deleteLater();
                });
                retry->start();
            }
        }
#endif
    });
}

AndroidAutoController::~AndroidAutoController()
{
    d->shutdown();
}

bool AndroidAutoController::supported() const
{
    return true;
}

void AndroidAutoController::setProjectionVisible(bool visible)
{
    d->projectionVisible = visible;
    std::lock_guard<std::mutex> lock(d->serviceMutex);
    if (d->video)
        d->video->setProjected(visible);
}

void AndroidAutoController::setNightMode(bool night)
{
    d->night = night;
    std::lock_guard<std::mutex> lock(d->serviceMutex);
    if (d->sensor)
        d->sensor->setNight(night);
}

void AndroidAutoController::sendKey(const QString &key)
{
    static const QHash<QString, int> codes = {
        {QStringLiteral("home"), sinkmsg::KEYCODE_HOME},
        {QStringLiteral("back"), sinkmsg::KEYCODE_BACK},
        {QStringLiteral("voice"), sinkmsg::KEYCODE_SEARCH},
        {QStringLiteral("playpause"), sinkmsg::KEYCODE_MEDIA_PLAY_PAUSE},
        {QStringLiteral("next"), sinkmsg::KEYCODE_MEDIA_NEXT},
        {QStringLiteral("previous"), sinkmsg::KEYCODE_MEDIA_PREVIOUS},
    };
    std::lock_guard<std::mutex> lock(d->serviceMutex);
    if (d->input && codes.contains(key))
        d->input->sendKey(codes.value(key));
}

void AndroidAutoController::setWirelessFilter(std::function<bool(const QString &)> filter)
{
    m_wirelessFilter = std::move(filter);
}

void AndroidAutoController::disconnectPhone()
{
    if (d->strand)
        d->strand->dispatch([p = d.get()] { p->onEntityQuit(0); });
}

QString AndroidAutoController::wirelessDevice() const
{
#ifdef RHU_HAVE_WIRELESS_AA
    if (m_wireless && (m_state == Connecting || m_state == Running))
        return m_wirelessDevice;
    return m_bootstrap ? m_bootstrap->lastDevice() : QString();
#else
    return {};
#endif
}

void AndroidAutoController::disconnectWireless()
{
    const bool activeWireless = m_wireless && (m_state == Connecting || m_state == Running);
    const bool bootstrapActive =
#ifdef RHU_HAVE_WIRELESS_AA
        m_bootstrap && !m_bootstrap->lastDevice().isEmpty();
#else
        false;
#endif
    if (!activeWireless && !bootstrapActive)
        return;

    qInfo("AA: Handy getrennt - Sitzung beenden, WLAN-Verbindung trennen");
    m_wirelessDevice.clear();
    if (activeWireless)
        disconnectPhone();
#ifdef RHU_HAVE_WIRELESS_AA
    if (m_bootstrap)
        m_bootstrap->disconnectDevice();
#endif
    // Alle Geräte am Access-Point abmelden (WLAN ist ausschließlich für Android Auto)
    auto *dump = new QProcess(this);
    connect(dump, &QProcess::finished, this, [dump](int, QProcess::ExitStatus) {
        const QByteArray out = dump->readAllStandardOutput();
        dump->deleteLater();
        static const QRegularExpression macRe(QStringLiteral("^([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}$"));
        for (const QByteArray &rawLine : out.split('\n')) {
            const QString line = QString::fromLatin1(rawLine).trimmed();
            if (!line.startsWith(QLatin1String("Station ")))
                continue;
            const QString mac = line.section(QLatin1Char(' '), 1, 1, QString::SectionSkipEmpty);
            if (macRe.match(mac).hasMatch())
                QProcess::startDetached(QStringLiteral("iw"),
                                        {QStringLiteral("dev"), QStringLiteral("wlan0"),
                                         QStringLiteral("station"), QStringLiteral("del"), mac});
        }
    });
    connect(dump, &QProcess::errorOccurred, this, [dump](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart)
            dump->deleteLater();
    });
    dump->start(QStringLiteral("iw"), {QStringLiteral("dev"), QStringLiteral("wlan0"),
                                       QStringLiteral("station"), QStringLiteral("dump")});
}

void AndroidAutoController::sendTouch(Action action, int actionIndex, const QList<TouchPoint> &points)
{
    std::lock_guard<std::mutex> lock(d->serviceMutex);
    if (!d->input)
        return;
    // VideoFrameItem liefert Koordinaten im ganzen Videobild (inkl. Ränder);
    // Android Auto erwartet sie im sichtbaren Bereich -> halben Rand abziehen.
    // Sonst sitzt jeder Tap um den oberen Rand zu tief.
    const VideoConfig &c = d->videoConfig;
    QList<TouchPoint> shifted = points;
    for (TouchPoint &p : shifted) {
        p.x -= c.marginWidth / 2;
        p.y -= c.marginHeight / 2;
    }
    d->input->sendTouch(action, actionIndex, shifted);
}

void AndroidAutoController::postState(State state, const QString &text, const QString &phone, bool wireless)
{
    QMetaObject::invokeMethod(this, [this, state, text, phone, wireless] {
        const bool becameRunning = state == Running && m_state != Running;
        const bool leftSession = state == Waiting && (m_state == Connecting || m_state == Running);
        m_state = state;
        m_statusText = text;
        m_phoneName = phone;
        m_wireless = wireless;
        if (leftSession || (!wireless && state != Waiting))
            m_wirelessDevice.clear();
        emit stateChanged();
        if (becameRunning && m_settings->autoStartAndroidAuto)
            emit projectionRequested();
    }, Qt::QueuedConnection);
}

void AndroidAutoController::postMediaPlaying(bool playing)
{
    QMetaObject::invokeMethod(this, [this, playing] {
        if (m_mediaPlaying == playing)
            return;
        m_mediaPlaying = playing;
        emit mediaPlayingChanged();
    }, Qt::QueuedConnection);
}

void AndroidAutoController::postExitRequest()
{
    QMetaObject::invokeMethod(this, [this] { emit exitRequested(); }, Qt::QueuedConnection);
}
