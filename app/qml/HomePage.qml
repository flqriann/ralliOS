import QtQuick
import Ralliart.Backend

// Startseite nach Vorlage (docs/design/vorlage-home.png):
// links groß Navigation bzw. Android Auto, rechts Telefon, Medien, Auto, Einstellungen.
Item {
    id: root
    property bool active: true
    signal open(string page)

    readonly property bool aaRunning: AndroidAuto.state === 3
    readonly property bool driving: Navigation.state === "active"
    readonly property bool showAA: aaRunning && Navigation.state === "idle"
    readonly property bool phoneConnected: Bluetooth.connectedName !== ""
    readonly property bool hasTrack: Bluetooth.playerAvailable && (Bluetooth.trackTitle !== "" || Bluetooth.playerPlaying)

    readonly property int g: Theme.gap
    readonly property int mapWidth: 400
    readonly property int rightX: mapWidth + g
    readonly property int rightW: width - rightX
    readonly property int rowH: (height - g) / 2

    // gestaffeltes Einblenden beim Öffnen der Seite
    component Reveal: Tile {
        id: rv
        property int delay: 0
        property bool shown: false
        opacity: shown ? 1 : 0
        transform: Translate { y: rv.shown ? 0 : 10; Behavior on y { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } } }
        Behavior on opacity { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        Timer { running: root.active; interval: rv.delay + 1; onTriggered: rv.shown = true }
        Connections { target: root; function onActiveChanged() { if (!root.active) rv.shown = false } }
    }

    // ---- Navigation / Android Auto ---------------------------------------------
    Reveal {
        id: navTile
        x: 0; y: 0; width: root.mapWidth; height: root.height
        delay: 0
        onClicked: root.open(root.showAA ? "aa" : "nav")

        // Karte erst kurz nach dem ersten Bild progressiv laden (schnellerer UI-Start)
        property bool mapReady: false
        Timer {
            interval: 250
            running: root.active && !navTile.mapReady
            onTriggered: navTile.mapReady = true
        }
        Loader {
            id: tileMapLoader
            anchors.fill: parent
            anchors.margins: 1
            active: root.visible && !root.showAA && navTile.mapReady
            opacity: status === Loader.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
            sourceComponent: NavMap {
                active: root.active
                interactive: false
                compact: true
            }
        }
        // Kartenverlauf oben abdunkeln, damit der Titel lesbar bleibt
        Rectangle {
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 1
            height: 70
            visible: !root.showAA
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.7) }
                GradientStop { position: 1; color: "transparent" }
            }
        }

        // Während der Route: nächstes Manöver und Restzeit
        Rectangle {
            visible: root.driving
            x: 10; y: 44
            width: parent.width - 20; height: 64
            radius: Theme.radius
            color: Qt.rgba(0.02, 0.024, 0.024, 0.94)
            border.color: Theme.lineStrong
            Row {
                x: 12; anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: Navigation.maneuverIcon || "turn-straight"
                    mirror: Navigation.maneuverMirror
                    size: 40; color: Theme.text
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        text: Theme.formatDistance(Navigation.maneuverDistance)
                        color: Theme.text
                        font.family: Theme.ui; font.pixelSize: 22; font.weight: Font.DemiBold
                    }
                    Text {
                        width: navTile.width - 100
                        text: Navigation.maneuverText
                        color: Theme.dim
                        font.family: Theme.ui; font.pixelSize: 16
                        elide: Text.ElideRight
                    }
                }
            }
        }
        Rectangle {
            visible: root.driving
            x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
            width: etaRow.implicitWidth + 24; height: 40
            radius: Theme.radius
            color: Qt.rgba(0.02, 0.024, 0.024, 0.94)
            border.color: Theme.lineStrong
            Row {
                id: etaRow
                anchors.centerIn: parent
                spacing: 10
                Text {
                    text: Theme.formatDuration(Navigation.remainingTime)
                    color: Theme.ok
                    font.family: Theme.ui; font.pixelSize: 18; font.weight: Font.DemiBold
                }
                Text {
                    text: Qt.formatTime(Navigation.eta, "HH:mm") + " · " + Theme.formatDistance(Navigation.remainingDistance)
                    color: Theme.dim
                    font.family: Theme.ui; font.pixelSize: 17
                }
            }
        }

        Column {
            anchors.centerIn: parent
            visible: root.showAA
            spacing: 14
            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 96; height: 96
                source: Theme.image("AndroidAuto.png")
                sourceSize.width: 192
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Android Auto"
                color: Theme.text
                font.family: Theme.ui; font.pixelSize: 19; font.weight: Font.Medium
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: AndroidAuto.phoneName !== ""
                text: AndroidAuto.phoneName
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 15
            }
        }
        title: root.showAA ? "" : qsTr("Navi")
        subtitle: root.showAA || root.driving ? "" : (!Gps.present ? qsTr("Kein GPS") : !Gps.fix ? qsTr("GPS sucht") : "")
    }

    // ---- Telefon -----------------------------------------------------------------
    Reveal {
        x: root.rightX; y: 0
        width: (root.rightW - root.g) / 2; height: root.rowH
        delay: 60
        title: qsTr("Telefon")
        subtitle: root.phoneConnected ? Bluetooth.connectedName : qsTr("Nicht verbunden")
        background: Theme.image("StreetNight.png")
        onClicked: root.open("phone")
    }

    // ---- Medien ------------------------------------------------------------------
    Reveal {
        id: mediaTile
        x: root.rightX + (root.rightW + root.g) / 2; y: 0
        width: root.width - x; height: root.rowH
        delay: 120
        title: qsTr("Medien")
        background: Theme.image("MedienHintergrund.png")
        backgroundDim: 0.45
        onClicked: root.open(root.aaRunning ? "aa" : "media")

        // Mitte: Cover vom Handy, sonst AA-Logo bzw. Musik-Symbol
        Item {
            id: art
            anchors.horizontalCenter: parent.horizontalCenter
            y: 44
            width: 72; height: 72
            Image {
                id: cover
                anchors.fill: parent
                visible: !root.aaRunning && status === Image.Ready && Bluetooth.coverUrl.toString() !== ""
                source: root.aaRunning ? "" : Bluetooth.coverUrl
                cache: false
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
            }
            Image {
                anchors.fill: parent
                visible: root.aaRunning
                source: Theme.image("AndroidAuto.png")
                sourceSize.width: 144
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            Icon {
                anchors.centerIn: parent
                visible: !root.aaRunning && !cover.visible
                name: "music"; size: 40
                color: root.hasTrack ? Theme.text : Theme.faint
            }
        }

        Column {
            x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
            width: parent.width - controls.width - 30
            spacing: 1
            visible: !root.aaRunning
            Text {
                width: parent.width
                text: root.hasTrack ? (Bluetooth.trackTitle || qsTr("Bluetooth")) : qsTr("Keine Wiedergabe")
                color: root.hasTrack ? Theme.text : Theme.dim
                font.family: Theme.ui; font.pixelSize: 16; font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: root.hasTrack && text !== ""
                text: Bluetooth.trackArtist
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 14
                elide: Text.ElideRight
            }
        }

        Row {
            id: controls
            anchors.right: parent.right; anchors.rightMargin: 8
            anchors.bottom: parent.bottom; anchors.bottomMargin: 4
            spacing: 2
            visible: !root.aaRunning
            enabled: Bluetooth.playerAvailable
            opacity: enabled ? 1 : 0.4
            Repeater {
                model: [
                    { icon: "prev", cmd: "Previous" },
                    { icon: Bluetooth.playerPlaying ? "pause" : "play", cmd: Bluetooth.playerPlaying ? "Pause" : "Play" },
                    { icon: "next", cmd: "Next" }
                ]
                Item {
                    required property var modelData
                    width: 44; height: 48
                    Icon {
                        anchors.centerIn: parent
                        name: parent.modelData.icon; size: 20
                        color: Theme.text
                        scale: ctl.pressed ? 0.85 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.fast } }
                    }
                    MouseArea { id: ctl; anchors.fill: parent; onClicked: Bluetooth.playerCommand(parent.modelData.cmd) }
                }
            }
        }
    }

    // ---- Auto (statisches Bild) -----------------------------------------------------
    Reveal {
        id: carTile
        x: root.rightX; y: root.rowH + root.g
        width: Math.round(root.rightW * 0.66); height: root.height - y
        delay: 180
        pressable: false
        Image {
            anchors.fill: parent
            anchors.margins: 1
            source: Theme.image("Car.png")
            sourceSize.width: 700
            fillMode: Image.PreserveAspectCrop
            smooth: true
            mipmap: true
        }
    }

    // ---- Einstellungen ----------------------------------------------------------------
    Reveal {
        x: carTile.x + carTile.width + root.g; y: carTile.y
        width: root.width - x; height: carTile.height
        delay: 240
        title: qsTr("Einstellungen")
        background: Theme.image("SettingsBG.png")
        backgroundDim: 0.2
        onClicked: root.open("settings")
        Icon {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 14
            name: "settings"; size: 64
            color: Theme.text
        }
    }
}
