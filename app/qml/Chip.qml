import QtQuick

// Kleine Kapsel: Info ("Bluetooth · Pixel 8") oder auswählbar (Profile, Presets)
Rectangle {
    id: root
    property string text
    property string iconName
    property color iconColor: Theme.redGlow
    property bool selectable: false
    property bool checked: false
    signal clicked()

    implicitWidth: row.implicitWidth + 28
    implicitHeight: 36
    radius: height / 2
    opacity: enabled ? 1 : 0.35
    color: checked ? Theme.red : (area.pressed ? Theme.line : Theme.cardHi)
    border.color: selectable && !checked ? Theme.line : "transparent"
    scale: area.pressed ? 0.94 : 1
    Behavior on color { ColorAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: Theme.normal } }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Icon {
            visible: root.iconName !== ""
            name: root.iconName
            size: 16
            color: root.checked ? "#ffffff" : root.iconColor
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            text: root.text
            color: root.checked ? "#ffffff" : (root.selectable ? Theme.text : Theme.dim)
            font.family: Theme.ui
            font.pixelSize: 17
            font.weight: root.checked ? Font.DemiBold : Font.Normal
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        anchors.margins: -6
        enabled: root.selectable
        onClicked: root.clicked()
    }
}
