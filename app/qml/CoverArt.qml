import QtQuick
import QtQuick.Effects

// Albumbild vom Handy (source) – sonst Platzhalter im Ralliart-Muster.
// active = rot leuchtend, sonst grau. Neue Bilder blenden weich über.
Item {
    id: root
    property bool active: true
    property string iconName: ""
    property url source
    readonly property bool hasImage: cover.status === Image.Ready && source.toString() !== ""

    Rectangle {
        id: art
        anchors.fill: parent
        radius: Theme.radiusSmall
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: root.active ? "#e8102a" : "#2a2d33" }
            GradientStop { position: 0.6; color: root.active ? "#7a0010" : "#16181c" }
            GradientStop { position: 1.0; color: root.active ? "#260005" : "#101114" }
        }
        layer.enabled: root.active && root.visible
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Theme.red
            shadowOpacity: 0.35
            shadowBlur: 1.0
            shadowVerticalOffset: 14
            shadowHorizontalOffset: 0
            blurMax: 40
        }
    }

    // schräge Rallye-Streifen
    Item {
        anchors.fill: parent
        clip: true
        Repeater {
            model: 9
            Rectangle {
                required property int index
                width: root.width * 0.07
                height: root.height * 2
                x: index * root.width * 0.16 - root.width * 0.3
                y: -root.height * 0.5
                rotation: 25
                color: Qt.rgba(0, 0, 0, 0.18)
            }
        }
    }

    // echtes Albumbild mit runden Ecken
    Item {
        id: coverHolder
        anchors.fill: parent
        opacity: root.hasImage ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        visible: opacity > 0
        layer.enabled: root.visible && coverHolder.visible
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: coverMask
            shadowEnabled: false
        }
        Image {
            id: cover
            anchors.fill: parent
            source: root.source
            sourceSize.width: 400; sourceSize.height: 400
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
            smooth: true
            onStatusChanged: if (status === Image.Ready && root.visible && root.source.toString() !== "") swap.restart()
        }
    }
    Rectangle {
        id: coverMask
        anchors.fill: parent
        radius: Theme.radiusSmall
        visible: false
        layer.enabled: coverHolder.layer.enabled
    }
    // kleiner "Pop" beim Wechsel des Bildes
    SequentialAnimation {
        id: swap
        NumberAnimation { target: root; property: "scale"; to: 0.97; duration: 120; easing.type: Easing.OutCubic }
        NumberAnimation { target: root; property: "scale"; to: 1.0; duration: 380; easing.type: Easing.OutBack }
    }

    Icon {
        anchors.centerIn: parent
        visible: root.iconName !== "" && !root.hasImage
        name: root.iconName
        size: root.width * 0.3
        color: root.active ? "#ffffff" : Theme.faint
        opacity: 0.85
    }
}
