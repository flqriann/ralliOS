import QtQuick

// Abschied beim Herunterfahren (~1,6 s), Gegenstück zu BootSplash:
// Bild wird schwarz, Schriftzug erscheint und zieht sich auseinander,
// Streifen fliegen hinaus, zum Schluss fällt alles zu einer roten Linie
// zusammen und erlischt (wie ein alter Röhrenbildschirm).
// Nur Typen aus Qt 6.8 verwenden (Pi-Image)!
Rectangle {
    id: root
    color: "#000000"
    opacity: 0

    MouseArea { anchors.fill: parent }   // keine Eingaben mehr

    Item {
        id: logo
        anchors.centerIn: parent
        width: stripes.width + 24 + word.width
        height: 70
        opacity: 0

        Row {
            id: stripes
            anchors.verticalCenter: parent.verticalCenter
            spacing: 9
            Repeater {
                model: 3
                Rectangle {
                    id: stripe
                    required property int index
                    width: 18; height: 52
                    color: Qt.darker(Theme.red, 1 + index * 0.35)
                    transform: [
                        Matrix4x4 { matrix: Qt.matrix4x4(1, -0.55, 0, 26, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1) },
                        Translate { id: fly; x: 0 }
                    ]
                    SequentialAnimation {
                        running: outro.running
                        PauseAnimation { duration: 620 + (2 - stripe.index) * 55 }
                        ParallelAnimation {
                            NumberAnimation { target: fly; property: "x"; to: 340; duration: 320; easing.type: Easing.InQuint }
                            NumberAnimation { target: stripe; property: "opacity"; to: 0; duration: 320; easing.type: Easing.InCubic }
                        }
                    }
                }
            }
        }

        Text {
            id: word
            anchors.left: stripes.right; anchors.leftMargin: 24
            anchors.verticalCenter: parent.verticalCenter
            text: "RALLIART"
            color: Theme.text
            font.family: Theme.display
            font.pixelSize: 50
            font.bold: true
            font.italic: true
            font.letterSpacing: 3
        }
    }

    // Rote Linie, auf die das Bild zusammenfällt
    Rectangle {
        id: line
        anchors.centerIn: parent
        width: parent.width; height: 2
        color: Theme.red
        opacity: 0
        Rectangle {   // heller Kern
            anchors.centerIn: parent
            width: parent.width * 0.4; height: 1
            color: "#ffd0d0"
        }
    }

    SequentialAnimation {
        id: outro
        running: true
        // UI ausblenden, Logo einblenden
        NumberAnimation { target: root; property: "opacity"; to: 1; duration: 220; easing.type: Easing.OutCubic }
        NumberAnimation { target: logo; property: "opacity"; to: 1; duration: 200; easing.type: Easing.OutCubic }
        PauseAnimation { duration: 160 }
        // Schriftzug zieht sich auseinander und verblasst, Streifen fliegen hinaus
        ParallelAnimation {
            NumberAnimation { target: word; property: "font.letterSpacing"; to: 26; duration: 520; easing.type: Easing.InCubic }
            NumberAnimation { target: word; property: "opacity"; to: 0; duration: 520; easing.type: Easing.InCubic }
        }
        // Röhren-Aus: Linie erscheint, wird kürzer, Punkt erlischt
        PropertyAction { target: logo; property: "visible"; value: false }
        NumberAnimation { target: line; property: "opacity"; to: 1; duration: 60 }
        NumberAnimation { target: line; property: "width"; to: 6; duration: 260; easing.type: Easing.InCubic }
        ParallelAnimation {
            NumberAnimation { target: line; property: "height"; to: 6; duration: 80 }
            NumberAnimation { target: line; property: "opacity"; to: 0; duration: 180; easing.type: Easing.InCubic }
        }
    }
}
