import QtQuick
import Ralliart
import Ralliart.Backend

// Rückfahrkamera. Erscheint automatisch im Rückwärtsgang.
Rectangle {
    id: root
    color: "black"
    property bool preview: false
    signal closeRequested()

    MouseArea { anchors.fill: parent }   // Eingaben darunter blockieren

    VideoFrameItem {
        id: video
        anchors.fill: parent
        source: Camera.frames
        mirror: Settings.cameraMirror
        fill: true
    }

    Text {
        anchors.centerIn: parent
        visible: !Camera.frames.active
        text: Camera.error || qsTr("Kamera startet …")
        color: Theme.dim
        font.family: Theme.display; font.pixelSize: 24
    }

    Rectangle {
        anchors.top: parent.top; anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 12
        width: label.width + 40; height: 40; radius: 20
        color: Qt.rgba(0, 0, 0, 0.6)
        border.width: 1
        border.color: Theme.red
        Text {
            id: label
            anchors.centerIn: parent
            text: root.preview ? qsTr("KAMERA-VORSCHAU") : qsTr("RÜCKWÄRTSGANG")
            color: Theme.text
            font.family: Theme.display; font.pixelSize: 20; font.bold: true; font.letterSpacing: 2
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottomMargin: 18
        width: safetyText.implicitWidth + 36; height: 40; radius: Theme.radius
        color: Qt.rgba(0, 0, 0, 0.72)
        border.width: 1
        border.color: Theme.lineStrong
        Text {
            id: safetyText
            anchors.centerIn: parent
            text: qsTr("Bitte Umgebung auf Sicherheit überprüfen")
            color: Theme.text
            font.family: Theme.ui; font.pixelSize: 18; font.weight: Font.Medium
        }
    }

    RoundButton {
        visible: root.preview
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14
        size: 52
        iconName: "close"
        onClicked: root.closeRequested()
    }
}
