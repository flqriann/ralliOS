import QtQuick
import QtQuick.Window
import Ralliart.Backend

Window {
    id: window
    width: 1024
    height: 600
    visible: true
    visibility: Qt.platform.os === "linux" && Qt.application.arguments.indexOf("--windowed") < 0
                ? Window.FullScreen : Window.Windowed
    color: "black"
    title: "Ralliart HU"

    // Seiten: home | aa | media | radio | phone | apps | eq | settings | display | camera
    property string page: "home"
    property bool cameraPreview: false
    property bool splashDone: false   // Startseite blendet schon während des Ausblendens ein

    readonly property bool projection: page === "aa"
    property bool callSeen: false   // laufender Anruf schon behandelt (AA-Wechsel nur einmal)
    readonly property string navKey: ({ radio: "media", eq: "media", display: "settings", nav: "" })[page] ?? page

    function openPage(p) {
        if (p === "camera") {
            cameraPreview = true
            Camera.start()
            return
        }
        if (p.startsWith("search")) {   // Zielsuche direkt öffnen ("search:linz")
            page = "nav"
            navPage.openSearch(p.split(":")[1] || "")
            return
        }
        if (p === "aa" && AndroidAuto.state !== 3) {
            toast.show("aa", "Android Auto", qsTr("Nicht verbunden"), false)
            return
        }
        if (p === "radio")
            mediaPage.source = "fm"
        else if (p === "media")
            mediaPage.source = "bt"
        page = (p === "radio") ? "media" : p
    }

    function showToast(icon, title, subtitle, accent) {
        toast.show(icon, title, subtitle, accent)
    }

    Binding { target: Theme; property: "night"; value: System.night }

    onProjectionChanged: AndroidAuto.setProjectionVisible(projection)

    Connections {
        target: AndroidAuto
        function onProjectionRequested() { window.page = "aa" }
        function onExitRequested() { window.page = "home" }
    }

    // ---- Benachrichtigungen ----------------------------------------------------
    Connections {
        target: Bluetooth
        function onPhoneConnected(name) { toast.show("bluetooth", qsTr("%1 verbunden").arg(name), "Bluetooth") }
        function onPhoneDisconnected(name) { toast.show("bluetooth", qsTr("%1 getrennt").arg(name), "", false) }
    }
    property int lastAaState: 0
    Connections {
        target: AndroidAuto
        function onStateChanged() {
            if (AndroidAuto.state === 3 && window.lastAaState !== 3)
                toast.show("aa", "Android Auto", AndroidAuto.phoneName || qsTr("verbunden"))
            window.lastAaState = AndroidAuto.state
        }
    }

    Item {
        id: shell
        anchors.fill: parent
        focus: true

        Rectangle { anchors.fill: parent; color: Theme.bg; visible: !window.projection }

        TopBar {
            id: top
            visible: !window.projection
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        }

        SideNav {
            id: side
            visible: !window.projection
            x: 8; anchors.top: top.bottom; anchors.topMargin: 8
            current: window.navKey
            onSelected: (p) => window.openPage(p)
        }

        // Inhaltsbereich rechts der Leiste, über der Touch-Leiste
        Item {
            id: pages
            visible: !window.projection
            anchors.left: side.right; anchors.leftMargin: 8
            anchors.right: parent.right; anchors.rightMargin: 8
            anchors.top: top.bottom; anchors.topMargin: 8
            anchors.bottom: bottom.top; anchors.bottomMargin: 8

            PageHost {
                anchors.fill: parent; active: window.page === "home"
                HomePage { anchors.fill: parent; active: parent.active && window.splashDone; onOpen: (p) => window.openPage(p) }
            }
            PageHost {
                anchors.fill: parent; active: window.page === "nav"
                NavPage {
                    id: navPage
                    anchors.fill: parent; active: parent.active
                    onToast: (icon, title, subtitle) => toast.show(icon, title, subtitle)
                }
            }
            PageHost {
                anchors.fill: parent; active: window.page === "media"
                MediaPage { id: mediaPage; anchors.fill: parent; active: parent.active }
            }
            PageHost {
                anchors.fill: parent; active: window.page === "phone"
                PhonePage { anchors.fill: parent; active: parent.active }
            }
            PageHost {
                anchors.fill: parent; active: window.page === "eq"
                EqualizerPage { active: parent.active }
            }
            PageHost {
                anchors.fill: parent; active: window.page === "settings" || window.page === "display"
                SettingsPage {
                    anchors.fill: parent
                    active: parent.active
                    onlyDisplay: window.page === "display"
                }
            }
        }

        BottomBar {
            id: bottom
            page: window.page
            z: 2   // bleibt auch über Android Auto sichtbar
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.leftMargin: 8; anchors.rightMargin: 8; anchors.bottomMargin: 4
            onAction: (id) => {
                switch (id) {
                case "nav":    window.openPage(window.page === "nav" ? "home" : "nav"); break
                case "aa":     window.openPage(window.page === "aa" ? "home" : "aa"); break
                case "home":
                    if (window.cameraPreview) {
                        Camera.stop()
                        window.cameraPreview = false
                    }
                    window.page = "home"
                    break
                case "camera": window.openPage("camera"); break
                case "eq":     window.openPage(window.page === "eq" ? "home" : "eq"); break
                case "night":  Settings.nightMode = System.night ? "day" : "night"; break
                case "mute":   Volume.muted = !Volume.muted; break
                }
            }
        }

        AndroidAutoPage {
            // über der unteren Leiste (Höhe passend zu kBarReserve in AndroidAutoController.cpp)
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.bottom: bottom.top; anchors.bottomMargin: 4
            visible: window.projection
            onBack: window.page = "home"
        }

        // ---- Overlays ----------------------------------------------------------
        Loader {
            anchors.fill: parent
            z: 80
            active: System.reverse || window.cameraPreview
            sourceComponent: CameraOverlay {
                preview: !System.reverse
                onCloseRequested: { window.cameraPreview = false; Camera.stop() }
            }
        }

        Toast {
            id: toast
            z: 10
            visible: opacity > 0 && !window.projection
            anchors.horizontalCenter: parent.horizontalCenter
            y: 8
        }

        VolumeOverlay {
            z: 15
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 120
        }

        Loader {
            anchors.fill: parent
            z: 60
            active: System.shutdownPending
            sourceComponent: ShutdownOverlay {}
        }

        // Anruf: wer ruft an, Annehmen/Ablehnen/Auflegen. Läuft Android Auto, zeigt
        // AA den Anruf selbst -> eigene Anzeige aus, stattdessen zur AA-Seite wechseln.
        Connections {
            target: Calls
            function onChanged() {
                const busy = Calls.state !== "idle"
                if (busy && !window.callSeen && AndroidAuto.state === 3 && window.page !== "aa")
                    window.openPage("aa")
                window.callSeen = busy
            }
        }
        Loader {
            anchors.fill: parent
            z: 30
            active: Calls.state !== "idle" && AndroidAuto.state !== 3
            sourceComponent: CallOverlay {}
        }

        // Abschiedsanimation beim Herunterfahren (über allem, auch Android Auto)
        Loader {
            anchors.fill: parent
            z: 100
            active: System.poweringOff
            sourceComponent: PowerOffAnimation {}
        }

        Loader {
            id: splash
            anchors.fill: parent
            z: 90
            active: true
            sourceComponent: BootSplash {
                onRevealing: window.splashDone = true
                onFinished: splash.active = false
            }
        }

        // ---- Tastatur: Desktop-Simulation + USB-/Lenkradtasten ------------------
        Keys.onPressed: (event) => {
            const aa = AndroidAuto.state === 3
            switch (event.key) {
            case Qt.Key_R:
                if (!System.simulated) return
                System.simulateReverse(!System.reverse)
                break
            case Qt.Key_I:
                if (!System.simulated) return
                System.simulateIgnition(!System.ignition)
                break
            case Qt.Key_L:
                if (!System.simulated) return
                System.simulateLights(!System.lights)
                break
            case Qt.Key_Escape:
            case Qt.Key_HomePage: window.page = "home"; break
            case Qt.Key_A: window.openPage("aa"); break
            case Qt.Key_Plus:
            case Qt.Key_VolumeUp: Volume.step(5); break
            case Qt.Key_Minus:
            case Qt.Key_VolumeDown: Volume.step(-5); break
            case Qt.Key_VolumeMute: Volume.muted = !Volume.muted; break
            case Qt.Key_MediaTogglePlayPause:
            case Qt.Key_MediaPlay:
                if (aa) AndroidAuto.sendKey("playpause")
                else Bluetooth.playerCommand(Bluetooth.playerPlaying ? "Pause" : "Play")
                break
            case Qt.Key_MediaNext:
                if (aa) AndroidAuto.sendKey("next"); else Bluetooth.playerCommand("Next")
                break
            case Qt.Key_MediaPrevious:
                if (aa) AndroidAuto.sendKey("previous"); else Bluetooth.playerCommand("Previous")
                break
            default: return
            }
            event.accepted = true
        }
    }
}
