import QtQuick

// Quellenwahl links auf der Medienseite (BT / FM)
Rectangle {
    id: root
    property string iconName
    property string label
    property bool active: false
    signal clicked()

    width: 92; height: 92
    radius: 20
    color: active ? Theme.redSoft : (area.pressed ? Theme.cardHi : Theme.card)
    border.color: active ? Qt.rgba(0.89, 0, 0.11, 0.5) : Theme.line
    scale: area.pressed ? 0.95 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: Theme.normal } }
    Behavior on border.color { ColorAnimation { duration: Theme.normal } }

    Column {
        anchors.centerIn: parent
        spacing: 6
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: root.iconName; size: 28
            color: root.active ? Theme.text : Theme.dim
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.label
            color: root.active ? Theme.text : Theme.dim
            font.family: Theme.ui; font.pixelSize: 14; font.weight: Font.DemiBold; font.letterSpacing: 1.5
        }
    }

    MouseArea { id: area; anchors.fill: parent; onClicked: root.clicked() }
}
