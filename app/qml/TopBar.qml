import QtQuick
import Ralliart.Backend

// Kopfzeile: Ralliart-Logo links, Uhrzeit + Datum mittig, Status rechts.
// (Außentemperatur aus der Vorlage ist ausgeblendet, bis ein Sensor da ist.)
Item {
    id: root
    height: Theme.topHeight

    Image {
        anchors.left: parent.left; anchors.leftMargin: Theme.margin
        anchors.verticalCenter: parent.verticalCenter
        source: Theme.image("Banner.png")
        height: 26
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
    }

    property var now: new Date()
    Timer {
        interval: 1000; running: root.visible; repeat: true; triggeredOnStart: true
        onTriggered: root.now = new Date()
    }
    Connections {
        target: System
        function onClockChanged() { root.now = new Date() }
    }

    Column {
        anchors.centerIn: parent
        spacing: 0
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.formatTime(root.now, "HH:mm")
            color: System.clockValid ? Theme.text : Theme.dim
            font.family: Theme.ui; font.pixelSize: 26; font.weight: Font.Medium
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: System.clockValid ? root.now.toLocaleDateString(Qt.locale("de_DE"), "dddd, d. MMMM yyyy")
                                    : qsTr("Uhrzeit nicht gestellt")
            color: System.clockValid ? Theme.text : Theme.red
            font.family: Theme.ui; font.pixelSize: 15
        }
    }

    Row {
        anchors.right: parent.right; anchors.rightMargin: Theme.margin + 4
        anchors.verticalCenter: parent.verticalCenter
        spacing: 18

        Icon {
            name: "aa"; size: 20; color: Theme.red
            anchors.verticalCenter: parent.verticalCenter
            visible: AndroidAuto.state === 3
        }
        Icon {
            name: "bluetooth"; size: 20
            color: Bluetooth.connectedName !== "" ? Theme.text : Theme.faint
            anchors.verticalCenter: parent.verticalCenter
        }
        Row {
            spacing: 8
            anchors.verticalCenter: parent.verticalCenter
            Icon {
                name: Volume.muted ? "mute" : "volume"; size: 20
                color: Volume.muted ? Theme.red : Theme.text
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: Volume.muted ? "–" : Volume.volume
                color: Theme.text
                font.family: Theme.ui; font.pixelSize: 19
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
