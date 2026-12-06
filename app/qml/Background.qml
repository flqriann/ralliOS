import QtQuick
import QtQuick.Shapes

// Schwarz mit rotem Schimmer von unten, der sehr langsam wandert.
// Läuft komplett auf der GPU (Shape mit Radialverlauf).
Rectangle {
    id: root
    color: Theme.bg

    property real drift: 0.5   // 0..1, horizontale Lage des Schimmers
    SequentialAnimation on drift {
        running: root.visible
        loops: Animation.Infinite
        NumberAnimation { to: 0.28; duration: 14000; easing.type: Easing.InOutSine }
        NumberAnimation { to: 0.72; duration: 18000; easing.type: Easing.InOutSine }
        NumberAnimation { to: 0.5; duration: 12000; easing.type: Easing.InOutSine }
    }

    Shape {
        anchors.fill: parent
        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: root.width * root.drift; centerY: root.height * 1.2
                centerRadius: root.width * 0.75
                focalX: centerX; focalY: centerY
                GradientStop { position: 0.0; color: Theme.night ? Qt.rgba(0.89, 0, 0.11, 0.10) : Qt.rgba(0.89, 0, 0.11, 0.18) }
                GradientStop { position: 1.0; color: Qt.rgba(0.89, 0, 0.11, 0) }
            }
            startX: 0; startY: 0
            PathLine { x: root.width; y: 0 }
            PathLine { x: root.width; y: root.height }
            PathLine { x: 0; y: root.height }
            PathLine { x: 0; y: 0 }
        }
        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: 0; centerY: 0
                centerRadius: root.width * 0.55
                focalX: 0; focalY: 0
                GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.03) }
                GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0) }
            }
            startX: 0; startY: 0
            PathLine { x: root.width; y: 0 }
            PathLine { x: root.width; y: root.height }
            PathLine { x: 0; y: root.height }
            PathLine { x: 0; y: 0 }
        }
    }
}
