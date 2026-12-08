import QtQuick

// Startanimation:
// - Am Pi (Vollbild): S00splash zeigt das identische /// RALLIART-Logo bereits ab
//   Kernel-Start auf /dev/fb0 -> hier nahtlos übernehmen und weich auf die Startseite blenden.
// - Am Desktop (--windowed): komplette Einflug-Animation.
// Nur Typen aus Qt 6.8 verwenden (Pi-Image)! Kein "Shear" (erst ab Qt 6.9).
Rectangle {
    id: root
    color: Theme.bg
    readonly property bool handoff: Qt.platform.os === "linux" && Qt.application.arguments.indexOf("--windowed") < 0
    signal revealing()
    signal finished()

    MouseArea { anchors.fill: parent }   // Eingaben darunter blockieren

    Item {
        id: logo
        anchors.centerIn: parent
        width: stripes.width + 24 + word.width
        height: 70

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
                    // Schrägstellung per Matrix (Scherung in x-Richtung)
                    transform: [
                        Matrix4x4 { matrix: Qt.matrix4x4(1, -0.55, 0, 26, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1) },
                        Translate { id: fly; x: root.handoff ? 0 : -260 }
                    ]
                    opacity: root.handoff ? 1 : 0
                    SequentialAnimation {
                        running: !root.handoff
                        PauseAnimation { duration: 40 + stripe.index * 55 }
                        ParallelAnimation {
                            NumberAnimation { target: fly; property: "x"; to: 0; duration: 340; easing.type: Easing.OutQuint }
                            NumberAnimation { target: stripe; property: "opacity"; to: 1; duration: 160 }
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
            font.letterSpacing: root.handoff ? 3 : 22
            opacity: root.handoff ? 1 : 0
        }
    }

    // Lichtstreif, der einmal über den Schriftzug wischt (nur Desktop-Animation)
    Rectangle {
        id: sweep
        width: 120; height: 140
        anchors.verticalCenter: parent.verticalCenter
        x: -200
        rotation: 18
        opacity: 0.0
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 0.5; color: Qt.rgba(1, 0.2, 0.25, 0.55) }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }

    // Nahtloser Übergang vom frühen Boot-Logo (S00splash) auf dem Pi
    SequentialAnimation {
        running: root.handoff
        PauseAnimation { duration: 120 }
        ScriptAction { script: root.revealing() }
        NumberAnimation { target: root; property: "opacity"; to: 0; duration: 320; easing.type: Easing.InCubic }
        ScriptAction { script: root.finished() }
    }

    // Komplette Animation am Desktop
    SequentialAnimation {
        running: !root.handoff
        PauseAnimation { duration: 200 }
        ParallelAnimation {
            NumberAnimation { target: word; property: "opacity"; to: 1; duration: 300; easing.type: Easing.OutCubic }
            NumberAnimation { target: word; property: "font.letterSpacing"; to: 3; duration: 480; easing.type: Easing.OutQuint }
            SequentialAnimation {
                PauseAnimation { duration: 100 }
                PropertyAction { target: sweep; property: "opacity"; value: 1 }
                NumberAnimation { target: sweep; property: "x"; to: root.width + 100; duration: 480; easing.type: Easing.InOutCubic }
            }
        }
        PauseAnimation { duration: 80 }
        ScriptAction { script: root.revealing() }
        NumberAnimation { target: root; property: "opacity"; to: 0; duration: 260; easing.type: Easing.InCubic }
        ScriptAction { script: root.finished() }
    }
}
