import QtQuick

// Runde Symboltaste für Karten-Overlays (≥ 48 px Trefferfläche)
Item {
    id: root
    property string icon
    property bool highlight: false   // rot (z. B. Route beenden)
    property bool boxed: false       // eigene Fläche (frei über der Karte)
    signal clicked()
    signal pressAndHold()

    width: 52; height: 52

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        visible: root.boxed || tap.pressed
        color: tap.pressed ? Theme.panelHi : Qt.rgba(0.02, 0.024, 0.024, 0.94)
        border.color: root.boxed ? Theme.lineStrong : "transparent"
    }
    Icon {
        anchors.centerIn: parent
        name: root.icon; size: 24
        color: root.highlight ? Theme.red : Theme.text
        scale: tap.pressed ? 0.9 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast } }
    }
    MouseArea {
        id: tap
        anchors.fill: parent
        onClicked: root.clicked()
        onPressAndHold: root.pressAndHold()
    }
}
