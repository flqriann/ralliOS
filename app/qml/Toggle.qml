import QtQuick

// Ein/Aus-Schalter mit Beschriftung; ganze Zeile antippbar
Item {
    id: root
    property string label
    property string iconName
    property bool checked: false
    signal toggled(bool checked)

    implicitHeight: 60
    implicitWidth: 300
    opacity: enabled ? 1 : 0.4

    Row {
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        spacing: 14
        Icon {
            visible: root.iconName !== ""
            name: root.iconName
            size: 22
            color: Theme.dim
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            text: root.label
            color: Theme.text
            font.family: Theme.ui
            font.pixelSize: 20
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Rectangle {
        id: track
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 58; height: 32; radius: 16
        color: root.checked ? Theme.red : Theme.cardHi
        border.color: root.checked ? "transparent" : Theme.line
        Behavior on color { ColorAnimation { duration: 150 } }
        Rectangle {
            width: 24; height: 24; radius: 12
            anchors.verticalCenter: parent.verticalCenter
            x: root.checked ? parent.width - width - 4 : 4
            color: "#ffffff"
            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: root.toggled(!root.checked)
    }
}
