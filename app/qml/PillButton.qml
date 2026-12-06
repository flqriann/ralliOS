import QtQuick
import QtQuick.Effects

// Text-Button mit runden Ecken. primary = rot (mit Leuchten), sonst dezent
Item {
    id: root
    property string text
    property string iconName
    property bool primary: false
    property bool checked: false
    property int fontSize: 18
    property bool breathe: false   // Leuchten pulsiert langsam (z. B. "Öffnen")
    signal clicked()

    implicitWidth: row.implicitWidth + 40
    implicitHeight: 52
    opacity: enabled ? 1 : 0.4
    scale: area.pressed ? 0.96 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

    Rectangle {
        id: face
        property real glow: 0.5
        anchors.fill: parent
        radius: Math.min(Theme.radiusSmall, height / 2)
        Behavior on color { ColorAnimation { duration: Theme.normal } }
        SequentialAnimation on glow {
            running: root.breathe && root.visible && (root.primary || root.checked)
            loops: Animation.Infinite
            NumberAnimation { to: 0.9; duration: 1400; easing.type: Easing.InOutSine }
            NumberAnimation { to: 0.35; duration: 1400; easing.type: Easing.InOutSine }
        }
        color: area.pressed ? (root.primary || root.checked ? Theme.redDark : Theme.line)
             : root.primary || root.checked ? Theme.red : Theme.cardHi
        layer.enabled: (root.primary || root.checked) && root.visible
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Theme.red
            shadowBlur: 0.8
            shadowOpacity: face.glow
            shadowVerticalOffset: 4
            shadowHorizontalOffset: 0
            blurMax: 24
        }
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 10
        Icon {
            visible: root.iconName !== ""
            name: root.iconName
            size: 20
            color: root.primary || root.checked ? "#ffffff" : Theme.text
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            text: root.text
            color: root.primary || root.checked ? "#ffffff" : Theme.text
            font.family: Theme.ui
            font.pixelSize: root.fontSize
            font.weight: Font.DemiBold
            font.letterSpacing: 0.5
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        onClicked: root.clicked()
    }
}
