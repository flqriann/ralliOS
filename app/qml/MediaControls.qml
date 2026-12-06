import QtQuick
import Ralliart.Backend

// Zurück / Play-Pause / Weiter für die Bluetooth-Wiedergabe
Row {
    id: root
    property int size: 76
    spacing: 36
    enabled: Bluetooth.playerAvailable

    RoundButton {
        anchors.verticalCenter: parent.verticalCenter
        size: root.size * 0.74
        iconName: "prev"
        onClicked: Bluetooth.playerCommand("Previous")
    }
    RoundButton {
        anchors.verticalCenter: parent.verticalCenter
        size: root.size
        primary: true
        iconName: Bluetooth.playerPlaying ? "pause" : "play"
        onClicked: Bluetooth.playerCommand(Bluetooth.playerPlaying ? "Pause" : "Play")
    }
    RoundButton {
        anchors.verticalCenter: parent.verticalCenter
        size: root.size * 0.74
        iconName: "next"
        onClicked: Bluetooth.playerCommand("Next")
    }
}
