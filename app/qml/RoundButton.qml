import QtQuick
import QtQuick.Effects

// Runder Icon-Button; "primary" = rot gefüllt mit Leuchten (Play/Pause)
Item {
    id: root
    property string iconName
    property bool primary: false
    property int size: 56
    property real iconScale: primary ? 0.45 : 0.54
    property bool ready: false
    signal clicked()

    Component.onCompleted: ready = true

    width: size; height: size
    opacity: enabled ? 1 : 0.35
    scale: area.pressed ? 0.9 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: Theme.normal } }

    Rectangle {
        id: disc
        anchors.fill: parent
        radius: width / 2
        color: root.primary ? (area.pressed ? Theme.redDark : Theme.red)
                            : (area.pressed ? Theme.cardHi : "transparent")
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        layer.enabled: root.primary && root.visible
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Theme.red
            shadowBlur: 1.0
            shadowOpacity: 0.7
            shadowVerticalOffset: 0
            shadowHorizontalOffset: 0
            blurMax: 32
        }
    }

    Icon {
        id: glyph
        anchors.centerIn: parent
        name: root.iconName
        size: Math.round(root.size * root.iconScale)
    }
    onIconNameChanged: if (ready) pop.restart()
    SequentialAnimation {
        id: pop
        NumberAnimation { target: glyph; property: "scale"; to: 0.6; duration: 90; easing.type: Easing.InCubic }
        NumberAnimation { target: glyph; property: "scale"; to: 1.0; duration: 260; easing.type: Easing.OutBack }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        anchors.margins: -8 // größere Trefferfläche
        onClicked: root.clicked()
    }
}
