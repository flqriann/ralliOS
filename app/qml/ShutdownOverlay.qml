import QtQuick
import QtQuick.Shapes
import Ralliart.Backend

// Zündung aus -> Countdown mit ablaufendem Ring, danach sauberes Herunterfahren
Rectangle {
    id: root
    color: Qt.rgba(0.02, 0.02, 0.03, 0.94)
    opacity: 0
    Component.onCompleted: opacity = 1
    Behavior on opacity { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }

    MouseArea { anchors.fill: parent } // Eingaben darunter blockieren

    readonly property real total: Math.max(1, Settings.shutdownDelay)
    property real progress: System.shutdownCountdown / total
    Behavior on progress { NumberAnimation { duration: 950; easing.type: Easing.Linear } }

    Column {
        anchors.centerIn: parent
        spacing: 26

        SectionLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Zündung aus")
        }

        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 200; height: 200
            Shape {
                anchors.fill: parent
                ShapePath {
                    fillColor: "transparent"; strokeColor: Qt.rgba(1, 1, 1, 0.08); strokeWidth: 8
                    PathAngleArc { centerX: 100; centerY: 100; radiusX: 92; radiusY: 92; startAngle: 0; sweepAngle: 360 }
                }
                ShapePath {
                    fillColor: "transparent"; strokeColor: Theme.red; strokeWidth: 8; capStyle: ShapePath.RoundCap
                    PathAngleArc { centerX: 100; centerY: 100; radiusX: 92; radiusY: 92; startAngle: -90; sweepAngle: 360 * root.progress }
                }
            }
            Text {
                id: count
                anchors.centerIn: parent
                text: System.shutdownCountdown
                color: Theme.text
                font.family: Theme.display; font.pixelSize: 84; font.weight: Font.Medium
                onTextChanged: tick.restart()
                SequentialAnimation {
                    id: tick
                    NumberAnimation { target: count; property: "scale"; to: 1.12; duration: 90; easing.type: Easing.OutCubic }
                    NumberAnimation { target: count; property: "scale"; to: 1.0; duration: 380; easing.type: Easing.OutBack }
                }
            }
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 14
            PillButton { width: 200; height: 56; text: qsTr("Weiterlaufen"); onClicked: System.cancelShutdown() }
            PillButton { width: 200; height: 56; text: qsTr("Jetzt aus"); iconName: "power"; primary: true; onClicked: System.powerOff() }
        }
    }
}
