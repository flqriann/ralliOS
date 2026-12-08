cmake_minimum_required(VERSION 3.21)
project(ralliart-hu VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)   # Valhalla-Header brauchen C++20
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Alles optional, damit die Oberflaeche auch am Desktop (Windows/Linux)
# ohne Fahrzeug-Hardware entwickelt werden kann.
option(RHU_WITH_ANDROIDAUTO "Android Auto ueber aasdk" OFF)
option(RHU_WITH_GSTREAMER  "GStreamer: Medien, Kamera, AA-Video/Audio" OFF)
option(RHU_WITH_ALSA       "ALSA-Lautstaerkeregler" OFF)
option(RHU_WITH_BLUEZ      "Bluetooth ueber BlueZ/D-Bus" OFF)
option(RHU_WITH_MAPLIBRE   "Vektorkarte mit MapLibre Native (OpenGL)" OFF)
option(RHU_WITH_VALHALLA   "Offline-Routing (Valhalla) + Adresssuche (Qt SQL)" OFF)

if(RHU_WITH_ANDROIDAUTO AND NOT RHU_WITH_GSTREAMER)
    message(FATAL_ERROR "RHU_WITH_ANDROIDAUTO benoetigt RHU_WITH_GSTREAMER (H.264-Decoder, PCM-Ausgabe)")
endif()

set(QT_COMPONENTS Core Gui Qml Quick Svg Network)  # QtQuick.Effects wird nur zur Laufzeit geladen
if(RHU_WITH_BLUEZ)
    list(APPEND QT_COMPONENTS DBus)
endif()
if(RHU_WITH_MAPLIBRE)
    list(APPEND QT_COMPONENTS OpenGL)
endif()
if(RHU_WITH_VALHALLA)
    list(APPEND QT_COMPONENTS Sql)
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS ${QT_COMPONENTS})
qt_standard_project_setup(REQUIRES 6.5)
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

qt_add_executable(ralliart-hu
    src/main.cpp
    src/core/AppSettings.h        src/core/AppSettings.cpp
    src/core/SystemControl.h      src/core/SystemControl.cpp
    src/core/GpioInputs.h         src/core/GpioInputs.cpp
    src/audio/VolumeControl.h     src/audio/VolumeControl.cpp
    src/audio/Equalizer.h         src/audio/Equalizer.cpp
    src/video/FrameSource.h       src/video/FrameSource.cpp
    src/video/VideoFrameItem.h    src/video/VideoFrameItem.cpp
    src/video/IconProvider.h      src/video/IconProvider.cpp
    src/camera/ReverseCamera.h    src/camera/ReverseCamera.cpp
    src/nav/GpsReceiver.h         src/nav/GpsReceiver.cpp
    src/nav/RouteEngine.h         src/nav/RouteEngine.cpp
    src/nav/Navigator.h           src/nav/Navigator.cpp
    src/nav/Speech.h              src/nav/Speech.cpp
    src/nav/PlaceSearch.h         src/nav/PlaceSearch.cpp
    src/nav/MapView.h             src/nav/MapView.cpp
    src/bluetooth/BluetoothManager.h
    src/bluetooth/CallManager.h
    src/bluetooth/CallManager.cpp
    src/aa/AndroidAutoController.h
)

# src/video zusaetzlich: qmltyperegistrar bindet QML_ELEMENT-Header per Dateiname ein
target_include_directories(ralliart-hu PRIVATE src src/video src/nav)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(ralliart-hu
    URI Ralliart
    VERSION 1.0
    QML_FILES
        qml/AndroidAutoPage.qml
        qml/AppsPage.qml
        qml/Background.qml
        qml/BootSplash.qml
        qml/BottomBar.qml
        qml/CameraOverlay.qml
        qml/Card.qml
        qml/Chip.qml
        qml/CoverArt.qml
        qml/EqualizerPage.qml
        qml/FadeText.qml
        qml/HomePage.qml
        qml/Icon.qml
        qml/Keyboard.qml
        qml/LevelBars.qml
        qml/Main.qml
        qml/MediaControls.qml
        qml/MediaPage.qml
        qml/NavButton.qml
        qml/NavMap.qml
        qml/NavPage.qml
        qml/PageHost.qml
        qml/PhonePage.qml
        qml/PillButton.qml
        qml/RalliartLogo.qml
        qml/RalliartStripes.qml
        qml/RoundButton.qml
        qml/SearchPanel.qml
        qml/SectionLabel.qml
        qml/SettingsPage.qml
        qml/ShutdownOverlay.qml
        qml/CallOverlay.qml
        qml/PowerOffAnimation.qml
        qml/SideNav.qml
        qml/Slider.qml
        qml/SourceTab.qml
        qml/Theme.qml
        qml/Tile.qml
        qml/Toast.qml
        qml/Toggle.qml
        qml/TopBar.qml
        qml/TrackProgress.qml
        qml/VolumeOverlay.qml
    RESOURCES
        assets/icons/aa.svg
        assets/icons/apps.svg
        assets/icons/back.svg
        assets/icons/backspace.svg
        assets/icons/bluetooth.svg
        assets/icons/camera.svg
        assets/icons/carplay.svg
        assets/icons/clock.svg
        assets/icons/close.svg
        assets/icons/eq.svg
        assets/icons/home.svg
        assets/icons/house.svg
        assets/icons/link.svg
        assets/icons/minus.svg
        assets/icons/moon.svg
        assets/icons/music.svg
        assets/icons/mute.svg
        assets/icons/navigation-filled.svg
        assets/icons/navigation.svg
        assets/icons/next.svg
        assets/icons/pause.svg
        assets/icons/phone.svg
        assets/icons/phone-hangup.svg
        assets/icons/keypad.svg
        assets/icons/play.svg
        assets/icons/plus.svg
        assets/icons/position.svg
        assets/icons/power.svg
        assets/icons/prev.svg
        assets/icons/radio.svg
        assets/icons/recenter.svg
        assets/icons/route.svg
        assets/icons/search.svg
        assets/icons/settings.svg
        assets/icons/smartphone.svg
        assets/icons/sun.svg
        assets/icons/trash.svg
        assets/icons/turn-arrive.svg
        assets/icons/turn-fork.svg
        assets/icons/turn-merge.svg
        assets/icons/turn-right.svg
        assets/icons/turn-roundabout.svg
        assets/icons/turn-sharp.svg
        assets/icons/turn-slight.svg
        assets/icons/turn-straight.svg
        assets/icons/turn-uturn.svg
        assets/icons/voice-off.svg
        assets/icons/voice.svg
        assets/icons/volume.svg
        assets/images/AndroidAuto.png
        assets/images/Banner.png
        assets/images/Car.png
        assets/images/MedienHintergrund.png
        assets/images/MitsubishiMotors.svg
        assets/images/SettingsBG.png
        assets/images/StreetNight.png
        assets/images/Symbole/Bluetooth.svg
        assets/images/Symbole/Einstellungen.svg
        assets/images/Symbole/Home.svg
        assets/images/Symbole/Lautstaerke.svg
        assets/images/Symbole/Musik.svg
        assets/images/Symbole/Telefon.svg
        assets/images/Symbole/Wetter/Mond.svg
        assets/images/Symbole/Wetter/Sonne.svg
        assets/images/Symbole/Wetter/Wolke.svg
        assets/fonts/Inter.ttf
)

target_link_libraries(ralliart-hu PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Svg Qt6::Network)
target_compile_definitions(ralliart-hu PRIVATE RHU_VERSION="${PROJECT_VERSION}")

# ---- optionale Backends ------------------------------------------------------
find_package(PkgConfig QUIET)

if(RHU_WITH_GSTREAMER)
    pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0)
    target_link_libraries(ralliart-hu PRIVATE PkgConfig::GST)
    target_compile_definitions(ralliart-hu PRIVATE RHU_HAVE_GSTREAMER)
    target_sources(ralliart-hu PRIVATE src/video/GstUtil.h src/video/GstUtil.cpp)
endif()

if(RHU_WITH_ALSA)
    pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)
    target_link_libraries(ralliart-hu PRIVATE PkgConfig::ALSA)
    target_compile_definitions(ralliart-hu PRIVATE RHU_HAVE_ALSA)
endif()

if(RHU_WITH_BLUEZ)
    target_sources(ralliart-hu PRIVATE
        src/bluetooth/BluetoothManager.cpp
        src/bluetooth/BluezAgent.h src/bluetooth/BluezAgent.cpp)
    if(RHU_WITH_GSTREAMER)
        # A2DP-Musik über bluez-alsa mit Equalizer
        target_sources(ralliart-hu PRIVATE src/bluetooth/BtAudioPlayer.h src/bluetooth/BtAudioPlayer.cpp)
    endif()
    target_link_libraries(ralliart-hu PRIVATE Qt6::DBus)
    target_compile_definitions(ralliart-hu PRIVATE RHU_HAVE_BLUEZ)
else()
    target_sources(ralliart-hu PRIVATE src/bluetooth/BluetoothManagerStub.cpp)
endif()

if(RHU_WITH_ANDROIDAUTO)
    find_package(Protobuf CONFIG QUIET)   # liefert absl-Abhaengigkeiten fuer protobuf >= 22
    # aasdkConfig.cmake laedt seine Abhaengigkeiten (AAPProto::aap_protobuf,
    # Boost::log_setup, ...) nicht selbst -> vorher bereitstellen
    find_package(Boost REQUIRED COMPONENTS system log log_setup)
    find_package(aap_protobuf REQUIRED CONFIG)
    find_package(aasdk REQUIRED CONFIG)
    pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
    target_sources(ralliart-hu PRIVATE
        src/aa/AndroidAutoController.cpp
        src/aa/AAServices.h          src/aa/AAServices.cpp
        src/aa/AAEntity.h            src/aa/AAEntity.cpp
        src/aa/H264Decoder.h         src/aa/H264Decoder.cpp
        src/aa/PcmOutput.h           src/aa/PcmOutput.cpp)
    if(RHU_WITH_BLUEZ)
        # Wireless AA: Bluetooth-RFCOMM-Handshake ueber BlueZ ProfileManager1
        target_sources(ralliart-hu PRIVATE src/aa/WirelessBootstrap.h src/aa/WirelessBootstrap.cpp)
        target_compile_definitions(ralliart-hu PRIVATE RHU_HAVE_WIRELESS_AA)
    endif()
    target_link_libraries(ralliart-hu PRIVATE AASDK::aasdk PkgConfig::LIBUSB Boost::system Boost::log)
    if(TARGET protobuf::libprotobuf)
        target_link_libraries(ralliart-hu PRIVATE protobuf::libprotobuf)
    endif()
    target_compile_definitions(ralliart-hu PRIVATE RHU_HAVE_ANDROIDAUTO BOOST_ALL_DYN_LINK)
else()
    target_sources(ralliart-hu PRIVATE src/aa/AndroidAutoControllerStub.cpp)
endif()

if(RHU_WITH_MAPLIBRE)
    find_package(QMapLibre REQUIRED COMPONENTS Core)
    target_link_libraries(ralliart-hu PRIVATE QMapLibre::Core Qt6::OpenGL)
    target_compile_definitions(ralliart-hu PRIVATE RHU_HAVE_MAPLIBRE)
endif()

if(RHU_WITH_VALHALLA)
    find_package(Boost REQUIRED)
    find_library(VALHALLA_LIB valhalla REQUIRED)
    target_link_libraries(ralliart-hu PRIVATE ${VALHALLA_LIB} Qt6::Sql Boost::headers)
    target_compile_definitions(ralliart-hu PRIVATE RHU_HAVE_VALHALLA RHU_HAVE_QTSQL)
endif()

install(TARGETS ralliart-hu RUNTIME DESTINATION bin)

if(UNIX AND NOT APPLE)
    add_executable(ralliart-splash src/splash/splash.c src/splash/splash_logo.h)
    install(TARGETS ralliart-splash RUNTIME DESTINATION bin)
endif()
