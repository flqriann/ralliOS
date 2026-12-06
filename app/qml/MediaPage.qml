import QtQuick
import QtQuick.Effects
import Ralliart.Backend

// Medien: Bluetooth (A2DP/AVRCP) und – vorbereitet – FM-Radio
Item {
    id: root
    property bool active: true
    property string source: "bt" // "bt" | "fm"

    readonly property bool playing: Bluetooth.playerAvailable && (Bluetooth.trackTitle !== "" || Bluetooth.playerPlaying)
    readonly property bool running: playing && Bluetooth.playerPlaying

    Column {
        id: tabs
        x: Theme.margin
        spacing: 12
        SourceTab { iconName: "bluetooth"; label: "BT"; active: root.source === "bt"; onClicked: root.source = "bt" }
        SourceTab { iconName: "radio"; label: "FM"; active: root.source === "fm"; onClicked: root.source = "fm" }
    }

    Card {
        revealed: root.active
        revealDelay: 60
        anchors.left: tabs.right; anchors.leftMargin: 16
        anchors.right: parent.right; anchors.rightMargin: Theme.margin
        anchors.top: parent.top; anchors.bottom: parent.bottom

        // Unscharfer Farbschimmer des Albumbilds im Hintergrund
        Image {
            id: backdrop
            anchors.fill: parent
            source: Bluetooth.coverUrl
            sourceSize.width: 160; sourceSize.height: 160
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
            visible: false
        }
        Rectangle {
            id: backdropMask
            anchors.fill: parent
            radius: Theme.radius
            visible: false
            layer.enabled: backdropEffect.visible
        }
        MultiEffect {
            id: backdropEffect
            anchors.fill: parent
            source: backdrop
            blurEnabled: true
            blur: 1.0
            blurMax: 64
            saturation: 0.3
            maskEnabled: true          // runde Ecken wie die Karte
            maskSource: backdropMask
            opacity: root.source === "bt" && backdrop.status === Image.Ready && Bluetooth.coverUrl.toString() !== "" ? 0.28 : 0
            visible: root.visible && opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.slow } }
        }

        // ---- Bluetooth -----------------------------------------------------------
        Item {
            anchors.fill: parent
            anchors.margins: 40
            opacity: root.source === "bt" ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

            CoverArt {
                id: cover
                source: Bluetooth.coverUrl
                width: 300; height: 300
                anchors.verticalCenter: parent.verticalCenter
                active: root.playing
                iconName: root.playing ? "" : "bluetooth"
            }
            Column {
                anchors.left: cover.right; anchors.leftMargin: 44
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10

                Row {
                    spacing: 12
                    SectionLabel {
                        text: Bluetooth.connectedName ? "Bluetooth · " + Bluetooth.connectedName : "Bluetooth"
                    }
                    LevelBars { anchors.verticalCenter: parent.verticalCenter; running: root.running; barHeight: 12 }
                }
                FadeText {
                    width: parent.width
                    value: root.playing ? (Bluetooth.trackTitle || qsTr("Bluetooth-Audio"))
                                       : (Bluetooth.connectedName ? qsTr("Pausiert") : qsTr("Kein Handy verbunden"))
                    color: root.playing ? Theme.text : Theme.dim
                    font.family: Theme.display; font.pixelSize: 34; font.weight: Font.DemiBold
                    wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight
                }
                FadeText {
                    width: parent.width
                    visible: root.playing
                    value: [Bluetooth.trackArtist, Bluetooth.trackAlbum].filter(s => s).join(" – ")
                    color: Theme.dim
                    font.family: Theme.ui; font.pixelSize: 20
                    elide: Text.ElideRight
                }
                Item { width: 1; height: 26 }
                TrackProgress {
                    width: parent.width
                    visible: root.playing
                    position: Bluetooth.trackPosition
                    duration: Bluetooth.trackDuration
                }
                Item { width: 1; height: 10 }
                MediaControls { spacing: 30 }
            }
        }

        // ---- FM-Radio (Hardware folgt) -------------------------------------------
        Item {
            anchors.fill: parent
            anchors.margins: 40
            opacity: root.source === "fm" ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

            Column {
                anchors.left: parent.left; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0
                SectionLabel { text: qsTr("FM-Radio") }
                Row {
                    spacing: 12
                    Text {
                        id: fmFreq
                        text: "87,5"
                        color: Theme.faint
                        font.family: Theme.display; font.pixelSize: 96; font.weight: Font.Medium; font.letterSpacing: 2
                    }
                    Text {
                        anchors.baseline: fmFreq.baseline
                        text: "MHz"
                        color: Theme.faint
                        font.family: Theme.display; font.pixelSize: 26
                    }
                }
                // Skala
                Item {
                    width: parent.width; height: 54
                    Repeater {
                        model: Math.max(0, Math.floor(parent.width / 14) + 1)
                        Rectangle {
                            required property int index
                            x: index * 14
                            anchors.bottom: parent.bottom
                            width: 2
                            height: index % 5 === 0 ? 34 : 18
                            color: Qt.rgba(1, 1, 1, index % 5 === 0 ? 0.3 : 0.15)
                        }
                    }
                }
                Item { width: 1; height: 28 }
                Text {
                    text: qsTr("Für FM-Radio wird ein Empfangsmodul benötigt (z. B. Si4703).")
                    color: Theme.dim
                    font.family: Theme.ui; font.pixelSize: 18
                }
            }
        }
    }
}
