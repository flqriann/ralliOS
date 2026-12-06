import QtQuick

// Fortschrittsbalken mit Zeiten (Bluetooth-Wiedergabe)
Column {
    id: root
    property real position: 0   // ms
    property real duration: 0   // ms
    spacing: 8

    Rectangle {
        width: parent.width; height: 4; radius: 2
        color: Qt.rgba(1, 1, 1, 0.1)
        Rectangle {
            height: parent.height; radius: 2
            id: fill
            readonly property real target: root.duration > 0 ? parent.width * Math.min(1, root.position / root.duration) : 0
            // kleine Schritte vorwärts gleiten, Sprünge (Zurück, Spulen, neuer Titel) sofort
            onTargetChanged: {
                const step = target - width
                if (root.visible && step > 0 && step < parent.width * 0.05) {
                    grow.to = target
                    grow.restart()
                } else {
                    grow.stop()
                    width = target
                }
            }
            Connections {
                target: root
                function onVisibleChanged() {
                    if (!root.visible) {
                        grow.stop()
                        fill.width = fill.target
                    }
                }
            }
            NumberAnimation { id: grow; target: fill; property: "width"; duration: 950; easing.type: Easing.Linear }
            Component.onCompleted: width = target
            color: Theme.red
        }
    }
    Item {
        width: parent.width; height: 16
        visible: root.duration > 0
        Text { text: Theme.formatTime(root.position); color: Theme.faint; font.family: Theme.ui; font.pixelSize: 16 }
        Text { anchors.right: parent.right; text: Theme.formatTime(root.duration); color: Theme.faint; font.family: Theme.ui; font.pixelSize: 16 }
    }
}
