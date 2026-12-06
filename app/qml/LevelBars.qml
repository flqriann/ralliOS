import QtQuick

// Kleine tanzende Pegelbalken neben "Läuft gerade" (rein optisch)
Row {
    id: root
    property bool running: true
    property color color: Theme.red
    property int barHeight: 14
    spacing: 3
    height: barHeight
    // bei Pause ausblenden statt einfrieren
    opacity: running ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.normal } }

    Repeater {
        model: 4
        Rectangle {
            id: bar
            required property int index
            anchors.bottom: parent.bottom
            width: 3; radius: 1.5
            color: root.color
            height: root.barHeight * 0.3
            readonly property var peaks: [0.9, 0.55, 1.0, 0.7]
            SequentialAnimation on height {
                running: root.running && root.visible
                loops: Animation.Infinite
                NumberAnimation { to: root.barHeight * bar.peaks[bar.index]; duration: 260 + bar.index * 70; easing.type: Easing.InOutSine }
                NumberAnimation { to: root.barHeight * 0.25; duration: 300 + bar.index * 50; easing.type: Easing.InOutSine }
                NumberAnimation { to: root.barHeight * bar.peaks[(bar.index + 2) % 4] * 0.8; duration: 240 + bar.index * 60; easing.type: Easing.InOutSine }
                NumberAnimation { to: root.barHeight * 0.35; duration: 280; easing.type: Easing.InOutSine }
            }
        }
    }
}
