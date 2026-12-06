import QtQuick
import Ralliart.Backend

// Kurz eingeblendete Lautstärke-Anzeige
Rectangle {
    id: root
    width: 380; height: 72
    radius: 36
    color: Qt.rgba(0.07, 0.07, 0.08, 0.95)
    border.color: Theme.line
    opacity: 0
    visible: opacity > 0
    property bool shown: false
    transform: Translate { y: root.shown ? 0 : 24; Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } } }

    function flash() {
        shown = true
        opacity = 1
        hideTimer.restart()
    }

    Behavior on opacity { NumberAnimation { duration: Theme.normal } }
    Timer { id: hideTimer; interval: 1500; onTriggered: { root.shown = false; root.opacity = 0 } }

    Connections {
        target: Volume
        function onVolumeChanged() { root.flash() }
        function onMutedChanged() { root.flash() }
    }

    Row {
        anchors.centerIn: parent
        spacing: 16
        Icon { name: Volume.muted ? "mute" : "volume"; size: 26; anchors.verticalCenter: parent.verticalCenter }
        Rectangle {
            width: 230; height: 6; radius: 3
            anchors.verticalCenter: parent.verticalCenter
            color: Qt.rgba(1, 1, 1, 0.1)
            Rectangle {
                width: parent.width * (Volume.muted ? 0 : Volume.volume / 100)
                height: parent.height; radius: 3
                color: Theme.red
                Behavior on width { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
            }
        }
        Text {
            width: 34
            text: Volume.muted ? "–" : Volume.volume
            color: Theme.text
            font.family: Theme.display; font.pixelSize: 21
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
