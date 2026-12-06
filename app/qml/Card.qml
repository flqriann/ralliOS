import QtQuick

// Glasfläche mit feinem Rand. "accent" = roter Verlauf (z. B. Android Auto).
// revealed/revealDelay: weiches Einblenden beim Öffnen einer Seite (gestaffelt).
Rectangle {
    id: root
    property bool accent: false
    property bool pressable: false
    property bool revealed: true
    property int revealDelay: 0
    signal clicked()

    radius: Theme.radius
    color: area.pressed ? Theme.cardHi : Theme.card
    border.color: accent ? Qt.rgba(0.89, 0, 0.11, 0.35) : Theme.line
    clip: true
    scale: area.pressed ? 0.985 : 1
    transform: Translate { id: shift }

    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: Theme.fast } }
    Behavior on border.color { ColorAnimation { duration: Theme.normal } }

    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        opacity: root.accent ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Qt.rgba(0.89, 0, 0.11, 0.22) }
            GradientStop { position: 0.6; color: Qt.rgba(1, 1, 1, 0.02) }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        enabled: root.pressable
        onClicked: root.clicked()
    }

    // ---- Einblenden ------------------------------------------------------------
    function hideNow() { reveal.stop(); root.opacity = 0; shift.y = 26 }
    onRevealedChanged: revealed ? reveal.restart() : hideNow()
    Component.onCompleted: if (!revealed) hideNow()

    SequentialAnimation {
        id: reveal
        PauseAnimation { duration: root.revealDelay }
        ParallelAnimation {
            NumberAnimation { target: root; property: "opacity"; to: 1; duration: 420; easing.type: Easing.OutCubic }
            NumberAnimation { target: shift; property: "y"; to: 0; duration: 560; easing.type: Easing.OutQuint }
        }
    }
}
