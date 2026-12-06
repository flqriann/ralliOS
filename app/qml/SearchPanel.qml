import QtQuick
import Ralliart.Backend

// Zielsuche: Eingabe oben, Treffer bzw. letzte Ziele in der Mitte, Tastatur unten.
// Langes Drücken auf einen Treffer speichert ihn als Zuhause.
Rectangle {
    id: root
    signal picked(var place)
    signal homeSaved(string name)

    property string query: ""
    readonly property var recent: {
        try {
            const parsed = JSON.parse(Settings.navRecent)
            return Array.isArray(parsed) ? parsed : []
        } catch (e) {
            return []
        }
    }
    readonly property var entries: query.length >= 2 ? Places.results : recent

    visible: opacity > 0
    enabled: opacity === 1
    opacity: 0
    color: Theme.bg
    radius: Theme.radius
    border.color: Theme.line
    Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

    function open(text) {
        const next = text || ""
        Places.clear()
        query = next
        keyboard.upper = true
        if (next.length >= 2)
            searchDelay.restart()
        else
            searchDelay.stop()
        opacity = 1
    }
    function close() {
        searchDelay.stop()
        opacity = 0
    }

    onQueryChanged: searchDelay.restart()
    Timer { id: searchDelay; interval: 250; onTriggered: Places.search(root.query) }

    MouseArea { anchors.fill: parent }   // nichts zur Karte durchlassen

    // ---- Eingabezeile ----------------------------------------------------------------
    Rectangle {
        id: field
        x: 10; y: 10
        width: parent.width - 20 - 58; height: 52
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.lineStrong

        Icon {
            id: searchIcon
            x: 16; anchors.verticalCenter: parent.verticalCenter
            name: "search"; size: 22; color: Theme.dim
        }
        Item {
            id: queryClip
            anchors.left: searchIcon.right; anchors.leftMargin: 12
            anchors.right: clearBtn.visible ? clearBtn.left : parent.right
            anchors.rightMargin: clearBtn.visible ? 4 : 16
            anchors.top: parent.top; anchors.bottom: parent.bottom
            clip: true
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, Math.max(0, queryClip.width - 4))
                    elide: Text.ElideLeft
                    textFormat: Text.PlainText
                    text: root.query !== "" ? root.query : qsTr("Ort, Straße, Adresse")
                    color: root.query !== "" ? Theme.text : Theme.faint
                    font.family: Theme.ui; font.pixelSize: 21
                }
                Rectangle {   // Schreibmarke
                    anchors.verticalCenter: parent.verticalCenter
                    width: 2; height: 24
                    color: Theme.red
                    SequentialAnimation on opacity {
                        running: root.visible; loops: Animation.Infinite
                        NumberAnimation { to: 0; duration: 500 }
                        NumberAnimation { to: 1; duration: 500 }
                    }
                }
            }
        }
        Item {
            id: clearBtn
            visible: root.query !== ""
            anchors.right: parent.right
            width: 48; height: parent.height
            Icon {
                anchors.centerIn: parent
                name: "close"; size: 18
                color: clearTap.pressed ? Theme.text : Theme.dim
            }
            MouseArea {
                id: clearTap
                anchors.fill: parent
                onClicked: {
                    root.query = ""
                    Places.clear()
                    keyboard.upper = true
                }
            }
        }
    }
    NavButton {
        anchors.right: parent.right; anchors.rightMargin: 10
        y: 10
        boxed: true
        icon: "close"
        onClicked: root.close()
    }

    // ---- Treffer -------------------------------------------------------------------------
    ListView {
        id: list
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: 10; anchors.rightMargin: 10
        anchors.top: field.bottom; anchors.topMargin: 6
        anchors.bottom: keyboard.top; anchors.bottomMargin: 6
        clip: true
        model: root.entries
        boundsBehavior: Flickable.StopAtBounds
        pressDelay: 120   // Scrollen vor Tippen: Knöpfe reagieren erst, wenn der Finger ruht
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            width: list.width; height: 48
            color: rowTap.pressed ? Theme.panelHi : "transparent"
            radius: Theme.radiusSmall
            Icon {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                name: root.query.length >= 2 ? (row.modelData.kind === 1 ? "navigation" : "route") : "clock"
                size: 20; color: Theme.dim
            }
            Text {
                x: 44; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 44 - dist.width - 20
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.modelData.name + (row.modelData.detail ? "  ·  " + row.modelData.detail : "")
                color: Theme.text
                font.family: Theme.ui; font.pixelSize: 19
            }
            Text {
                id: dist
                anchors.right: parent.right; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                visible: row.modelData.distance !== undefined && Gps.fix
                text: visible ? Theme.formatDistance(row.modelData.distance) : ""
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 16
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
            MouseArea {
                id: rowTap
                anchors.fill: parent
                onClicked: { root.picked(row.modelData); root.close() }
                onPressAndHold: {
                    Settings.homeName = row.modelData.name
                    Settings.homeLat = row.modelData.lat
                    Settings.homeLon = row.modelData.lon
                    root.homeSaved(row.modelData.name)
                }
            }
        }
    }
    Text {
        anchors.centerIn: list
        visible: list.count === 0
        text: root.query.length >= 2 ? (Places.busy ? "" : qsTr("Nichts gefunden"))
             : !Places.available ? qsTr("Keine Kartendaten") : ""
        color: Theme.dim
        font.family: Theme.ui; font.pixelSize: 18
    }

    Keyboard {
        id: keyboard
        anchors.left: parent.left; anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 10
        height: 244
        onKey: (t) => root.query += t
        onBackspace: root.query = root.query.slice(0, -1)
        onEnter: {
            if (root.query.length >= 2) {
                if (Places.results.length > 0) {
                    root.picked(Places.results[0])
                    root.close()
                }
            } else if (root.recent.length > 0) {
                root.picked(root.recent[0])
                root.close()
            }
        }
    }
}
