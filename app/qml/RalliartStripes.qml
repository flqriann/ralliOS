import QtQuick
import QtQuick.Shapes

// Drei schraege Rallye-Streifen (Rot -> Dunkelrot)
Item {
    id: root
    property int count: 3
    property real stripeWidth: height * 0.55
    property real spacing: height * 0.18
    property real skew: height * 0.6
    implicitWidth: count * (stripeWidth + spacing) + skew
    implicitHeight: 24

    Repeater {
        model: root.count
        Shape {
            required property int index
            x: index * (root.stripeWidth + root.spacing)
            width: root.stripeWidth + root.skew; height: root.height
            ShapePath {
                strokeWidth: -1
                fillColor: Qt.darker(Theme.red, 1 + index * 0.35)
                startX: root.skew; startY: 0
                PathLine { x: root.skew + root.stripeWidth; y: 0 }
                PathLine { x: root.stripeWidth; y: root.height }
                PathLine { x: 0; y: root.height }
                PathLine { x: root.skew; y: 0 }
            }
        }
    }
}
