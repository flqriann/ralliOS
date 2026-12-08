import QtQuick
import Ralliart.Backend

// Telefon: Anrufliste, Kontakte, Wählfeld und gekoppelte Bluetooth-Geräte
Item {
    id: root
    property bool active: true
    property string tab: Calls.available ? "history" : "devices" // history | contacts | keypad | devices
    property string dialText: ""
    property bool searchOpen: false
    property string contactQuery: ""
    property var filteredContacts: Calls.contacts

    function updateFilteredContacts() {
        filteredContacts = contactQuery.trim() === "" ? Calls.contacts : Calls.searchContacts(contactQuery)
    }

    function dialNumber(num) {
        if (!Calls.available || num === "")
            return
        Calls.dial(num)
    }

    onActiveChanged: {
        if (!active) {
            searchOpen = false
            contactQuery = ""
        } else if (Calls.available && tab === "devices" && Bluetooth.pairingMode === false) {
            // Bleibt auf dem zuletzt gewählten Tab
        } else if (!Calls.available && tab !== "devices") {
            tab = "devices"
        }
    }

    onContactQueryChanged: updateFilteredContacts()

    Connections {
        target: Calls
        function onChanged() {
            if (!Calls.available && root.tab !== "devices")
                root.tab = "devices"
            else if (Calls.available && root.tab === "devices" && !Bluetooth.pairingMode)
                root.tab = "history"
        }
        function onContactsChanged() { root.updateFilteredContacts() }
    }

    Component.onCompleted: updateFilteredContacts()

    // ---- Kopfzeile mit Tabs -------------------------------------------------------
    Item {
        id: header
        x: Theme.margin; width: parent.width - 2 * Theme.margin
        height: 54

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Chip {
                height: 48
                selectable: true
                checked: root.tab === "history"
                enabled: Calls.available
                iconName: "clock"
                text: qsTr("Anrufe")
                onClicked: { root.searchOpen = false; root.tab = "history" }
            }
            Chip {
                height: 48
                selectable: true
                checked: root.tab === "contacts"
                enabled: Calls.available
                iconName: "phone"
                text: qsTr("Kontakte")
                onClicked: root.tab = "contacts"
            }
            Chip {
                height: 48
                selectable: true
                checked: root.tab === "keypad"
                enabled: Calls.available
                iconName: "keypad"
                text: qsTr("Wählen")
                onClicked: { root.searchOpen = false; root.tab = "keypad" }
            }
            Chip {
                height: 48
                selectable: true
                checked: root.tab === "devices"
                iconName: "bluetooth"
                text: qsTr("Geräte")
                onClicked: { root.searchOpen = false; root.tab = "devices" }
            }
        }

        // Rechte Aktion je nach Tab
        PillButton {
            visible: root.tab === "devices"
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            iconName: Bluetooth.pairingMode ? "close" : "plus"
            text: Bluetooth.pairingMode ? qsTr("Fertig") : qsTr("Neues Handy")
            primary: Bluetooth.pairingMode
            enabled: Bluetooth.available
            onClicked: Bluetooth.pairingMode = !Bluetooth.pairingMode
        }

        Row {
            visible: root.tab === "contacts" && Calls.available
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PillButton {
                height: 48
                iconName: root.searchOpen ? "close" : "search"
                text: root.searchOpen ? qsTr("Fertig") : qsTr("Suchen")
                primary: root.searchOpen
                onClicked: {
                    root.searchOpen = !root.searchOpen
                    if (!root.searchOpen)
                        root.contactQuery = ""
                }
            }
        }

        Chip {
            visible: (root.tab === "history" || root.tab === "keypad") && Calls.available
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            height: 48
            selectable: true
            checked: !Calls.audioOnPhone
            iconName: Calls.audioOnPhone ? "smartphone" : "volume"
            text: Calls.audioOnPhone ? qsTr("Ton: Handy") : qsTr("Ton: Auto")
            onClicked: Calls.setAudioOnPhone(!Calls.audioOnPhone)
        }
    }

    // ---- Tab 1: Anrufliste --------------------------------------------------------
    Item {
        visible: root.tab === "history"
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: Theme.margin; anchors.rightMargin: Theme.margin
        anchors.top: header.bottom; anchors.topMargin: 12
        anchors.bottom: parent.bottom

        ListView {
            id: historyList
            anchors.fill: parent
            spacing: 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            pressDelay: 120
            model: Calls.callHistory

            delegate: Rectangle {
                id: histRow
                required property var modelData
                readonly property string titleText: modelData.name !== "" ? modelData.name : modelData.number
                readonly property bool isMissed: modelData.direction === "missed"
                readonly property bool isIncoming: modelData.direction === "incoming"
                width: historyList.width
                height: 70
                radius: Theme.radius
                color: histArea.pressed ? Theme.panelHi : Theme.panel
                border.color: Theme.line

                Row {
                    anchors.left: parent.left; anchors.leftMargin: 16
                    anchors.right: callIconBox.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 14

                    Rectangle {
                        width: 42; height: 42; radius: 21
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.cardHi
                        Icon {
                            anchors.centerIn: parent
                            name: histRow.isMissed ? "phone-hangup" : "phone"
                            size: 20
                            color: histRow.isMissed ? Theme.redGlow : (histRow.isIncoming ? Theme.ok : Theme.dim)
                        }
                    }

                    Column {
                        width: parent.width - 56
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text {
                            width: parent.width
                            text: histRow.titleText
                            color: histRow.isMissed ? Theme.redGlow : Theme.text
                            font.family: Theme.display; font.pixelSize: 20; font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            readonly property string dirLabel: histRow.isMissed ? qsTr("Verpasst")
                                : histRow.isIncoming ? qsTr("Eingehend") : qsTr("Ausgehend")
                            readonly property string subNum: histRow.modelData.name !== "" ? histRow.modelData.number : ""
                            text: [dirLabel, subNum, histRow.modelData.timeText].filter(s => s !== "").join(" · ")
                            color: Theme.dim
                            font.family: Theme.ui; font.pixelSize: 16
                            elide: Text.ElideRight
                        }
                    }
                }

                Rectangle {
                    id: callIconBox
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: 48; height: 48; radius: 24
                    color: Theme.cardHi
                    Icon { anchors.centerIn: parent; name: "phone"; size: 22; color: Theme.ok }
                }

                MouseArea {
                    id: histArea
                    anchors.fill: parent
                    onClicked: root.dialNumber(histRow.modelData.number)
                }
            }
        }

        Column {
            anchors.centerIn: parent
            visible: historyList.count === 0
            spacing: 14
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Calls.syncingPhonebook ? qsTr("Lädt Anrufliste …") : qsTr("Keine Anrufe")
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 20
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                PillButton {
                    visible: Calls.available && !Calls.syncingPhonebook
                    iconName: "clock"
                    text: qsTr("Aktualisieren")
                    onClicked: Calls.refreshPhonebook()
                }
                PillButton {
                    visible: Calls.available
                    iconName: "phone"
                    text: qsTr("Wahlwiederholung")
                    onClicked: Calls.redial()
                }
            }
        }
    }

    // ---- Tab 2: Kontakte ----------------------------------------------------------
    Item {
        visible: root.tab === "contacts"
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: Theme.margin; anchors.rightMargin: Theme.margin
        anchors.top: header.bottom; anchors.topMargin: 12
        anchors.bottom: parent.bottom

        // Suchleiste (nur aktiv wenn Suchen gedrückt)
        Rectangle {
            id: searchBar
            visible: root.searchOpen
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            height: 46
            radius: Theme.radius
            color: Theme.panel
            border.color: Theme.lineStrong

            Icon {
                id: searchIco
                x: 14; anchors.verticalCenter: parent.verticalCenter
                name: "search"; size: 20; color: Theme.dim
            }
            Text {
                anchors.left: searchIco.right; anchors.leftMargin: 10
                anchors.right: clearSearch.left; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: root.contactQuery !== "" ? root.contactQuery : qsTr("Name oder Nummer")
                color: root.contactQuery !== "" ? Theme.text : Theme.faint
                font.family: Theme.ui; font.pixelSize: 19
                elide: Text.ElideLeft
            }
            Item {
                id: clearSearch
                visible: root.contactQuery !== ""
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: 48; height: 46
                Icon { anchors.centerIn: parent; name: "close"; size: 18; color: Theme.dim }
                MouseArea { anchors.fill: parent; onClicked: root.contactQuery = "" }
            }
        }

        ListView {
            id: contactList
            anchors.left: parent.left; anchors.right: parent.right
            anchors.top: root.searchOpen ? searchBar.bottom : parent.top
            anchors.topMargin: root.searchOpen ? 8 : 0
            anchors.bottom: root.searchOpen ? contactKeyboard.top : parent.bottom
            anchors.bottomMargin: root.searchOpen ? 8 : 0
            spacing: 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            pressDelay: 120
            model: root.filteredContacts

            delegate: Rectangle {
                id: contactRow
                required property var modelData
                width: contactList.width
                height: 66
                radius: Theme.radius
                color: contactArea.pressed ? Theme.panelHi : Theme.panel
                border.color: Theme.line

                Column {
                    anchors.left: parent.left; anchors.leftMargin: 18
                    anchors.right: contactCallBtn.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width
                        text: contactRow.modelData.name
                        color: Theme.text
                        font.family: Theme.display; font.pixelSize: 20; font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: contactRow.modelData.number
                        color: Theme.dim
                        font.family: Theme.ui; font.pixelSize: 16
                        elide: Text.ElideRight
                    }
                }

                Rectangle {
                    id: contactCallBtn
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: 48; height: 48; radius: 24
                    color: Theme.cardHi
                    Icon { anchors.centerIn: parent; name: "phone"; size: 22; color: Theme.ok }
                }

                MouseArea {
                    id: contactArea
                    anchors.fill: parent
                    onClicked: root.dialNumber(contactRow.modelData.number)
                }
            }
        }

        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: contactList.verticalCenter
            visible: contactList.count === 0
            spacing: 12
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.contactQuery !== "" ? qsTr("Kein Treffer")
                    : Calls.syncingPhonebook ? qsTr("Lädt Kontakte …")
                    : qsTr("Keine Kontakte")
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 20
            }
            PillButton {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.contactQuery === "" && Calls.available && !Calls.syncingPhonebook
                iconName: "phone"
                text: qsTr("Kontakte laden")
                onClicked: Calls.refreshPhonebook()
            }
        }

        Keyboard {
            id: contactKeyboard
            visible: root.searchOpen
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            height: 204
            onKey: (t) => root.contactQuery += t
            onBackspace: root.contactQuery = root.contactQuery.slice(0, -1)
            onEnter: root.searchOpen = false
        }
    }

    // ---- Tab 3: Wählfeld ----------------------------------------------------------
    Item {
        visible: root.tab === "keypad"
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: Theme.margin; anchors.rightMargin: Theme.margin
        anchors.top: header.bottom; anchors.topMargin: 12
        anchors.bottom: parent.bottom

        // Links: Nummernanzeige + Anrufen / Löschen / Wahlwiederholung
        Card {
            id: dialBox
            anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
            width: Math.round(parent.width * 0.45)

            Column {
                anchors.left: parent.left; anchors.right: parent.right
                anchors.margins: 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 16

                Item {
                    width: parent.width
                    height: 82
                    Column {
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Text {
                            width: parent.width
                            text: root.dialText !== "" ? root.dialText : qsTr("Nummer eingeben")
                            color: root.dialText !== "" ? Theme.text : Theme.faint
                            font.family: Theme.display
                            font.pixelSize: root.dialText !== "" ? 32 : 22
                            font.weight: Font.Medium
                            elide: Text.ElideLeft
                        }
                        Text {
                            width: parent.width
                            readonly property string matchName: root.dialText.length >= 6 ? Calls.lookupContactName(root.dialText) : ""
                            visible: matchName !== ""
                            text: matchName
                            color: Theme.ok
                            font.family: Theme.ui; font.pixelSize: 18
                            elide: Text.ElideRight
                        }
                    }
                }

                Rectangle {
                    width: parent.width; height: 60; radius: 30
                    color: dialCallArea.pressed ? Qt.darker(Theme.ok, 1.3)
                         : (root.dialText !== "" ? Theme.ok : Theme.cardHi)
                    opacity: root.dialText !== "" ? 1 : 0.45
                    Row {
                        anchors.centerIn: parent
                        spacing: 10
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "phone"; size: 24; color: "#ffffff" }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Anrufen")
                            color: "#ffffff"
                            font.family: Theme.display; font.pixelSize: 20; font.weight: Font.DemiBold
                        }
                    }
                    MouseArea {
                        id: dialCallArea
                        anchors.fill: parent
                        enabled: root.dialText !== "" && Calls.available
                        onClicked: {
                            const num = root.dialText
                            root.dialText = ""
                            root.dialNumber(num)
                        }
                    }
                }

                Row {
                    width: parent.width
                    spacing: 10
                    PillButton {
                        width: (parent.width - 10) / 2
                        height: 52
                        iconName: "backspace"
                        text: qsTr("Löschen")
                        enabled: root.dialText !== ""
                        onClicked: root.dialText = root.dialText.slice(0, -1)
                    }
                    PillButton {
                        width: (parent.width - 10) / 2
                        height: 52
                        iconName: "clock"
                        text: qsTr("Letzte")
                        enabled: Calls.available
                        onClicked: Calls.redial()
                    }
                }
            }
        }

        // Rechts: 3×4 Ziffernblock
        Grid {
            id: dialGrid
            anchors.left: dialBox.right; anchors.leftMargin: 16
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            columns: 3
            columnSpacing: 10
            rowSpacing: 10

            readonly property real keyW: (width - 20) / 3
            readonly property real keyH: Math.min(82, (parent.height - 30) / 4)

            Repeater {
                model: [
                    { main: "1", sub: "" },  { main: "2", sub: "ABC" }, { main: "3", sub: "DEF" },
                    { main: "4", sub: "GHI" }, { main: "5", sub: "JKL" }, { main: "6", sub: "MNO" },
                    { main: "7", sub: "PQRS" }, { main: "8", sub: "TUV" }, { main: "9", sub: "WXYZ" },
                    { main: "*", sub: "" },  { main: "0", sub: "+" },   { main: "#", sub: "" }
                ]
                Rectangle {
                    id: dKey
                    required property var modelData
                    width: dialGrid.keyW
                    height: dialGrid.keyH
                    radius: Theme.radius
                    color: dKeyArea.pressed ? Theme.lineStrong : Theme.panel
                    border.color: Theme.line

                    Column {
                        anchors.centerIn: parent
                        spacing: 0
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: dKey.modelData.main
                            color: Theme.text
                            font.family: Theme.display; font.pixelSize: 28; font.weight: Font.Medium
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: dKey.modelData.sub !== ""
                            text: dKey.modelData.sub
                            color: Theme.dim
                            font.family: Theme.ui; font.pixelSize: 12; font.letterSpacing: 1
                        }
                    }

                    MouseArea {
                        id: dKeyArea
                        anchors.fill: parent
                        onClicked: {
                            if (root.dialText.length < 24)
                                root.dialText += dKey.modelData.main
                        }
                        onPressAndHold: {
                            if (dKey.modelData.main === "0" && root.dialText.length < 24)
                                root.dialText += "+"
                        }
                    }
                }
            }
        }
    }

    // ---- Tab 4: Gekoppelte Bluetooth-Geräte ---------------------------------------
    Item {
        visible: root.tab === "devices"
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: Theme.margin; anchors.rightMargin: Theme.margin
        anchors.top: header.bottom; anchors.topMargin: 10
        anchors.bottom: parent.bottom

        Text {
            id: btStatus
            readonly property string statusText: Bluetooth.pairingRequest !== "" ? qsTr("Kopplung: %1").arg(Bluetooth.pairingRequest)
                : Bluetooth.pairingMode ? qsTr("Sichtbar als „%1“").arg(Bluetooth.adapterName)
                : Bluetooth.reconnectName !== "" ? qsTr("Verbinde mit %1 …").arg(Bluetooth.reconnectName)
                : ""
            visible: statusText !== ""
            text: statusText
            color: Bluetooth.pairingMode || Bluetooth.pairingRequest !== "" ? Theme.redGlow : Theme.dim
            font.family: Theme.ui; font.pixelSize: 18
        }

        ListView {
            id: list
            anchors.left: parent.left; anchors.right: parent.right
            anchors.top: btStatus.visible ? btStatus.bottom : parent.top
            anchors.topMargin: btStatus.visible ? 8 : 0
            anchors.bottom: parent.bottom
            spacing: 12
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            pressDelay: 120
            model: Bluetooth.devices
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
}
