import QtQuick
import Ralliart.Backend

// Telefonliste: gekoppelte Handys, Verbindung und Dienste pro Handy
Item {
    id: root
    property bool active: true

    // ---- Kopfzeile ---------------------------------------------------------------
    Item {
        id: header
        x: Theme.margin; width: parent.width - 2 * Theme.margin
        height: 56

        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            SectionLabel { text: qsTr("Telefone") }
            Text {
                text: Bluetooth.pairingRequest !== "" ? qsTr("Kopplung: %1").arg(Bluetooth.pairingRequest)
                    : Bluetooth.pairingMode ? qsTr("Sichtbar als „%1“").arg(Bluetooth.adapterName)
                    : Bluetooth.reconnectName !== "" ? qsTr("Verbinde mit %1 …").arg(Bluetooth.reconnectName)
                    : ""
                color: Bluetooth.pairingMode || Bluetooth.pairingRequest !== "" ? Theme.redGlow : Theme.dim
                font.family: Theme.ui; font.pixelSize: 18
            }
        }
        PillButton {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            iconName: Bluetooth.pairingMode ? "close" : "plus"
            text: Bluetooth.pairingMode ? qsTr("Fertig") : qsTr("Neues Handy")
            primary: Bluetooth.pairingMode
            enabled: Bluetooth.available
            onClicked: Bluetooth.pairingMode = !Bluetooth.pairingMode
        }
    }

    // ---- Liste ---------------------------------------------------------------------
    ListView {
        id: list
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: Theme.margin; anchors.rightMargin: Theme.margin
        anchors.top: header.bottom; anchors.topMargin: 14
        anchors.bottom: parent.bottom
        spacing: 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        pressDelay: 120   // Scrollen vor Tippen: Knöpfe reagieren erst, wenn der Finger ruht
        model: Bluetooth.devices
        // Handys kommen/gehen weich (koppeln, entfernen)
        add: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.slow; easing.type: Easing.OutCubic } }
        remove: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.normal } }
        displaced: Transition { NumberAnimation { property: "y"; duration: Theme.slow; easing.type: Easing.OutQuint } }

        Text {
            anchors.centerIn: parent
            visible: list.count === 0
            text: Bluetooth.available ? qsTr("Noch kein Handy gekoppelt") : qsTr("Bluetooth startet …")
            color: Theme.dim
            font.family: Theme.ui; font.pixelSize: 20
        }

        delegate: Card {
            id: phone
            required property var modelData
            required property int index
            property bool confirmRemove: false
            width: list.width
            height: 138
            accent: modelData.connected
            revealed: root.active
            revealDelay: 60 + index * 70

            Timer { id: removeReset; interval: 3000; onTriggered: phone.confirmRemove = false }
            Connections {
                target: root
                function onActiveChanged() {
                    if (!root.active) {
                        removeReset.stop()
                        phone.confirmRemove = false
                    }
                }
            }

            // Symbol + Name + Status
            Rectangle {
                id: badge
                x: 22; y: 22
                width: 48; height: 48; radius: 24
                color: phone.modelData.connected ? Theme.red : Theme.cardHi
                Behavior on color { ColorAnimation { duration: Theme.slow } }
                Icon { anchors.centerIn: parent; name: "smartphone"; size: 24; color: "#ffffff" }
            }
            Column {
                anchors.left: badge.right; anchors.leftMargin: 16
                anchors.verticalCenter: badge.verticalCenter
                spacing: 3
                Text {
                    text: phone.modelData.name
                    color: Theme.text
                    font.family: Theme.display; font.pixelSize: 20; font.weight: Font.DemiBold
                }
                Text {
                    text: phone.modelData.disconnecting ? qsTr("Trennt …")
                        : phone.modelData.connecting ? qsTr("Verbindet …")
                        : phone.modelData.connected ? qsTr("Verbunden")
                        : phone.modelData.recentIndex === 0 ? qsTr("Zuletzt verbunden") : qsTr("Nicht verbunden")
                    color: phone.modelData.disconnecting || phone.modelData.connecting ? Theme.dim
                         : phone.modelData.connected ? Theme.ok : Theme.dim
                    font.family: Theme.ui; font.pixelSize: 17
                }
            }

            Row {
                anchors.right: parent.right; anchors.rightMargin: 18
                anchors.verticalCenter: badge.verticalCenter
                spacing: 14
                PillButton {
                    height: 48
                    iconName: "link"
                    text: phone.modelData.connected ? qsTr("Trennen") : qsTr("Verbinden")
                    primary: !phone.modelData.connected && !phone.confirmRemove
                    enabled: !phone.modelData.disconnecting && !phone.modelData.connecting
                    onClicked: phone.modelData.connected ? Bluetooth.disconnectDevice(phone.modelData.path)
                                                         : Bluetooth.connectDevice(phone.modelData.path)
                }
                RoundButton {
                    visible: !phone.confirmRemove
                    size: 48
                    iconName: "trash"
                    onClicked: {
                        phone.confirmRemove = true
                        removeReset.restart()
                    }
                }
                PillButton {
                    visible: phone.confirmRemove
                    height: 48
                    iconName: "trash"
                    text: qsTr("Sicher?")
                    primary: true
                    onClicked: {
                        removeReset.stop()
                        phone.confirmRemove = false
                        Bluetooth.removeDevice(phone.modelData.path)
                    }
                }
            }

            // Dienste, die das Handy anbietet – antippen zum (Ab)wählen
            Row {
                x: 22; y: 86
                spacing: 10
                Chip {
                    visible: phone.modelData.hasPhone
                    selectable: true; checked: phone.modelData.usePhone
                    iconName: "phone"; text: qsTr("Telefon")
                    onClicked: Bluetooth.setProfileEnabled(phone.modelData.path, "phone", !checked)
                }
                Chip {
                    visible: phone.modelData.hasMusic
                    selectable: true; checked: phone.modelData.useMusic
                    iconName: "music"; text: qsTr("Musik")
                    onClicked: Bluetooth.setProfileEnabled(phone.modelData.path, "music", !checked)
                }
                Chip {
                    visible: phone.modelData.hasAndroidAuto
                    selectable: true; checked: phone.modelData.useAndroidAuto
                    iconName: "aa"; text: "Android Auto"
                    onClicked: Bluetooth.setProfileEnabled(phone.modelData.path, "androidauto", !checked)
                }
                Chip {
                    visible: phone.modelData.hasCarPlay
                    selectable: true; enabled: false
                    iconName: "carplay"; text: "CarPlay"
                }
            }
        }
    }
}
