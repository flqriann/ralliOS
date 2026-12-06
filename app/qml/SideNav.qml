import QtQuick

// Linke Leiste wie in der Vorlage: Icon über Label, aktiver Eintrag rot.
Rectangle {
    id: root
    property string current: "home"
    signal selected(string page)

    readonly property var entries: [
        { page: "home",     icon: "home",     label: qsTr("HOME") },
        { page: "media",    icon: "music",    label: qsTr("MEDIEN") },
        { page: "phone",    icon: "phone",    label: qsTr("TELEFON") },
        { page: "settings", icon: "settings", label: qsTr("EINSTELLUNGEN") },
    ]

    width: Theme.navWidth
    height: column.height + 16
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.line

    Column {
        id: column
        anchors.centerIn: parent
        spacing: 4
        Repeater {
            model: root.entries
            Item {
                id: entry
                required property var modelData
                readonly property bool active: root.current === modelData.page
                width: root.width - 8; height: 76

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSmall
                    color: tap.pressed ? Theme.panelHi : "transparent"
                }
                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: entry.modelData.icon
                        size: 26
                        color: entry.active ? Theme.red : Theme.text
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: root.width - 8
                        horizontalAlignment: Text.AlignHCenter
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 9
                        text: entry.modelData.label
                        color: entry.active ? Theme.red : Theme.text
                        Behavior on color { ColorAnimation { duration: Theme.fast } }
                        font.family: Theme.ui; font.pixelSize: 12; font.weight: Font.Medium
                    }
                }
                MouseArea { id: tap; anchors.fill: parent; onClicked: root.selected(entry.modelData.page) }
            }
        }
    }
}
