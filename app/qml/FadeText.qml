import QtQuick

// Text, der beim Wechsel kurz aus- und wieder einblendet (z. B. neuer Titel)
Text {
    id: root
    property string value
    property int slide: 8
    property bool ready: false

    transform: Translate { id: shift }
    Component.onCompleted: { text = value; ready = true }

    onValueChanged: {
        if (!ready)
            return
        if (!visible) {
            swap.stop()
            opacity = 1
            shift.y = 0
            text = value
            return
        }
        if (text !== value || swap.running)
            swap.restart()
    }

    SequentialAnimation {
        id: swap
        ParallelAnimation {
            NumberAnimation { target: root; property: "opacity"; to: 0; duration: 140; easing.type: Easing.InCubic }
            NumberAnimation { target: shift; property: "y"; to: -root.slide; duration: 140; easing.type: Easing.InCubic }
        }
        ScriptAction { script: root.text = root.value }   // aktueller Wert zum Zeitpunkt des Tauschs
        PropertyAction { target: shift; property: "y"; value: root.slide }
        ParallelAnimation {
            NumberAnimation { target: root; property: "opacity"; to: 1; duration: 320; easing.type: Easing.OutCubic }
            NumberAnimation { target: shift; property: "y"; to: 0; duration: 420; easing.type: Easing.OutQuint }
        }
    }
}
