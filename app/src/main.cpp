#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTimer>

#include "aa/AndroidAutoController.h"
#include "audio/Equalizer.h"
#include "audio/VolumeControl.h"
#include "bluetooth/BluetoothManager.h"
#include "bluetooth/CallManager.h"
#include "camera/ReverseCamera.h"
#include "core/AppSettings.h"
#include "core/SystemControl.h"
#include "nav/GpsReceiver.h"
#include "nav/Navigator.h"
#include "nav/PlaceSearch.h"
#include "nav/Speech.h"
#include "video/IconProvider.h"

#if defined(RHU_HAVE_GSTREAMER) && defined(RHU_HAVE_BLUEZ)
#include "bluetooth/BtAudioPlayer.h"
#endif
#ifdef RHU_HAVE_GSTREAMER
#include <gst/gst.h>
#endif

namespace {
// Schriften sind in die App eingebettet (assets/fonts, SIL Open Font License)
void loadFonts()
{
    for (const char *font : {"Inter.ttf"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/qt/qml/Ralliart/assets/fonts/") + QLatin1String(font));
}

template <typename T>
void exposeSingleton(const char *name, T *instance)
{
    QQmlEngine::setObjectOwnership(instance, QQmlEngine::CppOwnership);
    qmlRegisterSingletonInstance("Ralliart.Backend", 1, 0, name, instance);
}
} // namespace

int main(int argc, char *argv[])
{
#ifdef RHU_HAVE_GSTREAMER
    gst_init(&argc, &argv);
#endif
#ifdef RHU_HAVE_MAPLIBRE
    // MapLibre rendert mit OpenGL ES in die Qt-Quick-Szene
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Ralliart"));
    app.setApplicationName(QStringLiteral("ralliart-hu"));
    app.setApplicationVersion(QStringLiteral(RHU_VERSION));
    loadFonts();

    AppSettings settings;
    SystemControl system(&settings);
    VolumeControl volume(&settings);
    Equalizer equalizer(&settings);
    ReverseCamera camera(&settings);
    BluetoothManager bluetooth(&settings);
    CallManager calls(&settings);
    AndroidAutoController androidAuto(&settings);
    GpsReceiver gps;
    Speech speech;
    Navigator navigator(&gps, &speech, &settings);
    PlaceSearch places(&gps);

    // ---- Querverbindungen -----------------------------------------------------
    // Tag/Nacht an Android Auto weitergeben
    androidAuto.setNightMode(system.night());
    QObject::connect(&system, &SystemControl::nightChanged, &androidAuto,
                     [&] { androidAuto.setNightMode(system.night()); });
    // Telefonliste entscheidet, welches Handy Android Auto kabellos starten darf
    androidAuto.setWirelessFilter([&bluetooth](const QString &device) { return bluetooth.androidAutoAllowed(device); });
    // Uhr ohne Internet: Zeit aus dem GPS-Signal
    QObject::connect(&gps, &GpsReceiver::timeReceived, &system, &SystemControl::setClockFromGps);
    // Rückwärtsgang -> Kamera an/aus
    QObject::connect(&system, &SystemControl::reverseChanged, &camera, [&] {
        if (system.reverse())
            camera.start();
        else
            camera.stop();
    });
    if (system.reverse())
        camera.start();
    // Musik vom Handy über Bluetooth (mit Equalizer); pausieren, wenn AA Musik spielt
#if defined(RHU_HAVE_GSTREAMER) && defined(RHU_HAVE_BLUEZ)
    bool syncingVolume = false;
    BtAudioPlayer btAudio;
    QObject::connect(&bluetooth, &BluetoothManager::musicStreamChanged, &btAudio, &BtAudioPlayer::setStream);
    // Handy-Lautstärke und Radio-Lautstärke sind ein gemeinsamer Regler (Ping-Pong verhindern)
    btAudio.setCarVolume(volume.volume());
    QObject::connect(&btAudio, &BtAudioPlayer::phoneVolumeChanged, &volume, [&](int vol) {
        if (syncingVolume)
            return;
        syncingVolume = true;
        volume.setVolume(vol);
        syncingVolume = false;
    });
    QObject::connect(&volume, &VolumeControl::volumeChanged, &btAudio, [&] {
        if (syncingVolume)
            return;
        syncingVolume = true;
        btAudio.setCarVolume(volume.volume());
        syncingVolume = false;
    });
#endif
    // "Trennen" in der Telefonliste: war es das Android-Auto-Handy, auch AA-Sitzung
    // und WLAN trennen (sonst läuft Android Auto über WLAN einfach weiter)
    QObject::connect(&bluetooth, &BluetoothManager::disconnectRequested, &androidAuto, [&](const QString &path) {
        if (!path.isEmpty() && path == androidAuto.wirelessDevice())
            androidAuto.disconnectWireless();
    });
    QObject::connect(&androidAuto, &AndroidAutoController::mediaPlayingChanged, &bluetooth, [&] {
        if (androidAuto.mediaPlaying() && bluetooth.playerPlaying())
            bluetooth.playerCommand(QStringLiteral("Pause"));
    });

    exposeSingleton("Settings", &settings);
    exposeSingleton("System", &system);
    exposeSingleton("Volume", &volume);
    exposeSingleton("Equalizer", &equalizer);
    exposeSingleton("Camera", &camera);
    exposeSingleton("Bluetooth", &bluetooth);
    exposeSingleton("Calls", &calls);
    exposeSingleton("AndroidAuto", &androidAuto);
    exposeSingleton("Gps", &gps);
    exposeSingleton("Navigation", &navigator);
    exposeSingleton("Places", &places);
    exposeSingleton("Speech", &speech);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icon"), new IconProvider);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Ralliart", "Main");

    // Entwicklerhilfe: RHU_PAGE=<home|aa|media|radio|phone|apps|eq|settings> RHU_SCREENSHOT=datei.png
    if (!engine.rootObjects().isEmpty()) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        const QString shot = qEnvironmentVariable("RHU_SCREENSHOT");
        int shotDelay = 2500;
        if (qEnvironmentVariableIsSet("RHU_SCREENSHOT_DELAY")) {
            bool ok = false;
            const int parsed = qEnvironmentVariableIntValue("RHU_SCREENSHOT_DELAY", &ok);
            if (ok && parsed >= 0)
                shotDelay = parsed;
        }
        const int overlayAt = shot.isEmpty() ? 1400 : qMax(0, shotDelay - 700);

        if (window && qEnvironmentVariableIsSet("RHU_PAGE"))
            QMetaObject::invokeMethod(window, "openPage", Q_ARG(QVariant, qEnvironmentVariable("RHU_PAGE")));
        if (window && qEnvironmentVariableIsSet("RHU_FORCE_PAGE"))
            window->setProperty("page", qEnvironmentVariable("RHU_FORCE_PAGE"));
        if (qEnvironmentVariableIntValue("RHU_NIGHT") == 1)
            system.simulateLights(true);
        if (qEnvironmentVariableIntValue("RHU_SHUTDOWN_DEMO") == 1)
            system.simulateIgnition(false);
        if (qEnvironmentVariableIntValue("RHU_VOLUME_DEMO") == 1) {
            QTimer::singleShot(overlayAt, &volume, [&] {
                volume.step(volume.volume() >= 100 ? -5 : 5);
            });
        }
        if (window && qEnvironmentVariableIntValue("RHU_TOAST_DEMO") == 1) {
            QTimer::singleShot(overlayAt, window, [window] {
                QMetaObject::invokeMethod(window, "openPage", Q_ARG(QVariant, QStringLiteral("aa")));
            });
        }
        // RHU_NAV_DEMO="lat,lon,Name": Zielführung starten (Desktop: Testfahrt)
        const QStringList demo = qEnvironmentVariable("RHU_NAV_DEMO").split(QLatin1Char(','));
        if (demo.size() == 3) {
            bool okLat = false;
            bool okLon = false;
            const double lat = demo[0].toDouble(&okLat);
            const double lon = demo[1].toDouble(&okLon);
            if (okLat && okLon && lat >= -90.0 && lat <= 90.0 && lon >= -180.0 && lon <= 180.0)
                navigator.navigateTo(lat, lon, demo[2]);
        }
        // RHU_POWEROFF_AT=<ms>: Herunterfahren auslösen (Desktop: nur Animation)
        if (qEnvironmentVariableIsSet("RHU_POWEROFF_AT")) {
            bool ok = false;
            const int ms = qEnvironmentVariableIntValue("RHU_POWEROFF_AT", &ok);
            if (ok && ms >= 0)
                QTimer::singleShot(ms, &system, &SystemControl::powerOff);
        }
        if (window && !shot.isEmpty()) {
            QTimer::singleShot(shotDelay, window, [window, shot] {
                window->grabWindow().save(shot);
                QCoreApplication::quit();
            });
        }
    }

    return app.exec();
}
