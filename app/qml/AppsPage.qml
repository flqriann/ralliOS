import QtQuick
import QtQuick.Effects

// App-Auswahl: 4 × 2 große Kacheln
Item {
    id: root
    property bool active: true
    signal open(string page)

    readonly property var apps: [
        { page: "aa",       icon: "aa",       label: "Android Auto", hot: true },
        { page: "media",    icon: "music",    label: qsTr("Medien") },
        { page: "radio",    icon: "radio",    label: qsTr("FM-Radio"), soon: true },
        { page: "phone",    icon: "phone",    label: qsTr("Telefon") },
        { page: "eq",       icon: "eq",       label: qsTr("Equalizer") },
        { page: "camera",   icon: "camera",   label: qsTr("Kamera") },
        { page: "display",  icon: "sun",      label: qsTr("Anzeige") },
        { page: "settings", icon: "settings", label: qsTr("Einstellungen") },
    ]

    Grid {
        id: grid
        anchors.fill: parent
        anchors.leftMargin: 60; anchors.rightMargin: 60
        anchors.topMargin: 18; anchors.bottomMargin: 4
        columns: 4
        spacing: 22
        readonly property real tileW: (width - 3 * spacing) / 4
        readonly property real tileH: (height - spacing) / 2

        Repeater {
            model: root.apps
            Card {
                id: tile
                required property var modelData
                required property int index
                width: grid.tileW; height: grid.tileH
                radius: 24
                pressable: true
                revealed: root.active
                revealDelay: index * 40
                onClicked: root.open(modelData.page)

                Rectangle {
                    id: bubble
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height * 0.19
                    width: 84; height: 84; radius: 26
                    border.color: tile.modelData.hot ? "transparent" : Theme.line
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: tile.modelData.hot ? "#ff2a3d" : "#2a2d33" }
                        GradientStop { position: 1.0; color: tile.modelData.hot ? "#8a0012" : "#121418" }
                    }
                    layer.enabled: tile.modelData.hot === true
                    layer.effect: MultiEffect {
                        shadowEnabled: true; shadowColor: Theme.red; shadowOpacity: 0.55
                        shadowBlur: 1.0; shadowVerticalOffset: 8; shadowHorizontalOffset: 0; blurMax: 32
                    }
                    Icon { anchors.centerIn: parent; name: tile.modelData.icon; size: 40; color: "#ffffff" }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: bubble.bottom; anchors.topMargin: 18
                    text: tile.modelData.label
                    color: Theme.text
                    font.family: Theme.ui
                    font.pixelSize: 18
                    font.letterSpacing: 0.8
                }
                SectionLabel {
                    visible: tile.modelData.soon === true
                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14
                    text: qsTr("bald")
                    font.pixelSize: 13
                    color: Theme.faint
                }
            }
        }
    }
}
