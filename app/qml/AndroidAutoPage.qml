import QtQuick
import Ralliart
import Ralliart.Backend

// Vollbild-Projektion. Ohne Verbindung: kurzer Hinweis.
Rectangle {
    id: root
    color: "black"
    signal back()

    readonly property bool running: AndroidAuto.state === 3

    VideoFrameItem {
        anchors.fill: parent
        visible: root.running
        source: AndroidAuto.frames
        touchTarget: root.running ? AndroidAuto : null
    }

    Item {
        anchors.fill: parent
        visible: !root.running || !AndroidAuto.frames.active

        Background { anchors.fill: parent }

        Column {
            anchors.centerIn: parent
            spacing: 22

            Rectangle {
                id: aaBadge
                anchors.horizontalCenter: parent.horizontalCenter
                width: 120; height: 120; radius: 36
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: "#ff2a3d" }
                    GradientStop { position: 1.0; color: "#8a0012" }
                }
                Icon { anchors.centerIn: parent; name: "aa"; size: 56; color: "#ffffff" }
                SequentialAnimation {
                    running: AndroidAuto.state === 2 && root.visible
                    loops: Animation.Infinite
                    onRunningChanged: if (!running) aaBadge.opacity = 1.0
                    NumberAnimation { target: aaBadge; property: "opacity"; to: 0.4; duration: 700 }
                    NumberAnimation { target: aaBadge; property: "opacity"; to: 1.0; duration: 700 }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: !AndroidAuto.supported ? qsTr("Nicht verfügbar")
                    : AndroidAuto.state === 2 ? qsTr("Verbindet …")
                    : qsTr("Warte auf Handy")
                color: Theme.text
                font.family: Theme.display; font.pixelSize: 28; font.weight: Font.DemiBold
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: AndroidAuto.supported && AndroidAuto.state !== 2
                text: qsTr("Startet automatisch, sobald ein gekoppeltes Handy in der Nähe ist")
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 19
            }
        }

        RoundButton {
            x: Theme.margin; y: 14
            size: 52
            iconName: "back"
            onClicked: root.back()
        }
    }
}
