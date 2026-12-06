import QtQuick
import Ralliart.Backend

// Navigation: Karte groß, Manöver oben links, Ankunft unten links.
// Ohne Route: Suchfeld, "Nach Hause", GPS-Status.
Item {
    id: root
    property bool active: true
    signal toast(string icon, string title, string subtitle)

    readonly property string navState: Navigation.state
    readonly property bool routing: navState === "routing"
    readonly property bool driving: navState === "active"
    readonly property bool hasRoute: driving || navState === "arrived"
    readonly property NavMap navMap: navMapLoader.item as NavMap

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.line
        clip: true

        Loader {
            id: navMapLoader
            anchors.fill: parent
            anchors.margins: 1
            active: root.visible
            sourceComponent: NavMap {
                active: root.active
                onUserInteracted: overviewTimer.stop()
            }
        }
    }

    onVisibleChanged: {
        if (!visible) {
            overviewTimer.stop()
        } else if (root.hasRoute && root.navMap) {
            overviewTimer.stop()
            root.navMap.follow = true
        }
    }
    onActiveChanged: {
        if (active && root.hasRoute && root.navMap) {
            overviewTimer.stop()
            root.navMap.follow = true
        }
    }

    // Neue Route: einmal ganz zeigen, dann der Position folgen
    Connections {
        target: Navigation
        function onRouteChanged() {
            if (Navigation.routeShape.length > 1 && root.navMap) {
                root.navMap.follow = false
                root.navMap.view.fitRoute(70)
                overviewTimer.restart()
            }
        }
    }
    Timer {
        id: overviewTimer
        interval: 2500
        onTriggered: if (root.navMap) root.navMap.follow = true
    }

    // ---- Manöver (oben links) ---------------------------------------------------------
    Rectangle {
        id: maneuver
        visible: root.driving
        x: 12; y: 12
        width: 300
        height: maneuverCol.height + 24
        radius: Theme.radius
        color: Qt.rgba(0.02, 0.024, 0.024, 0.94)
        border.color: Theme.lineStrong

        Column {
            id: maneuverCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 10
            Row {
                spacing: 14
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: Navigation.maneuverIcon || "turn-straight"
                    mirror: Navigation.maneuverMirror
                    size: 56
                    color: Theme.text
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: maneuverCol.width - 70
                    spacing: 2
                    Text {
                        text: Theme.formatDistance(Navigation.maneuverDistance)
                        color: Theme.text
                        font.family: Theme.ui; font.pixelSize: 30; font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        text: Navigation.maneuverText
                        color: Theme.text
                        font.family: Theme.ui; font.pixelSize: 19
                        wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight
                    }
                    Text {
                        visible: text !== ""
                        text: Navigation.maneuverDetail
                        color: Theme.dim
                        font.family: Theme.ui; font.pixelSize: 16
                    }
                }
            }
            // Spuren
            Row {
                visible: Navigation.lanes.length > 0 && Navigation.maneuverDistance < 1500
                spacing: 4
                Repeater {
                    model: Navigation.lanes
                    Rectangle {
                        required property var modelData
                        width: 34; height: 38; radius: Theme.radiusSmall
                        color: modelData.active ? Theme.panelHi : "transparent"
                        border.color: modelData.active ? Theme.lineStrong : Theme.line
                        Icon {
                            anchors.centerIn: parent
                            name: parent.modelData.icon
                            mirror: parent.modelData.mirror
                            size: 24
                            color: parent.modelData.active ? Theme.text : Theme.faint
                        }
                    }
                }
            }
        }
    }

    // ---- Ankunft (unten links) -----------------------------------------------------------
    Rectangle {
        visible: root.hasRoute
        x: 12
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        width: 300; height: 76
        radius: Theme.radius
        color: Qt.rgba(0.02, 0.024, 0.024, 0.94)
        border.color: Theme.lineStrong

        Column {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                text: root.navState === "arrived" ? qsTr("Angekommen") : Theme.formatDuration(Navigation.remainingTime)
                color: Theme.ok
                font.family: Theme.ui; font.pixelSize: 22; font.weight: Font.DemiBold
            }
            Text {
                visible: root.driving
                text: Qt.formatTime(Navigation.eta, "HH:mm") + " · " + Theme.formatDistance(Navigation.remainingDistance)
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 17
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            NavButton {
                icon: Settings.navVoice ? "voice" : "voice-off"
                onClicked: Settings.navVoice = !Settings.navVoice
                onPressAndHold: Navigation.repeatAnnouncement()
            }
            NavButton {
                icon: "close"
                highlight: true
                onClicked: Navigation.stop()
            }
        }
    }

    // ---- ohne Route: Suche --------------------------------------------------------------
    Row {
        visible: !root.hasRoute
        x: 12; y: 12
        spacing: 8
        Rectangle {
            width: 300; height: 52
            radius: Theme.radius
            color: searchTap.pressed ? Theme.panelHi : Qt.rgba(0.02, 0.024, 0.024, 0.94)
            border.color: Theme.lineStrong
            Row {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Icon { name: "search"; size: 22; color: Theme.text; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.routing ? qsTr("Berechne Route") : qsTr("Ziel suchen")
                    color: root.routing ? Theme.text : Theme.dim
                    font.family: Theme.ui; font.pixelSize: 19
                }
            }
            MouseArea { id: searchTap; anchors.fill: parent; enabled: !root.routing; onClicked: search.open() }
        }
        Rectangle {
            visible: Settings.homeName !== "" && !root.routing
            width: 52; height: 52
            radius: Theme.radius
            color: homeTap.pressed ? Theme.panelHi : Qt.rgba(0.02, 0.024, 0.024, 0.94)
            border.color: Theme.lineStrong
            Icon { anchors.centerIn: parent; name: "house"; size: 24; color: Theme.text }
            MouseArea { id: homeTap; anchors.fill: parent; onClicked: root.goHome() }
        }
    }

    // GPS-Status (nur wenn etwas fehlt)
    Rectangle {
        visible: !Gps.fix
        anchors.right: parent.right; anchors.rightMargin: 12
        y: 12
        width: gpsText.implicitWidth + 28; height: 36
        radius: Theme.radius
        color: Qt.rgba(0.02, 0.024, 0.024, 0.94)
        border.color: Theme.lineStrong
        Text {
            id: gpsText
            anchors.centerIn: parent
            text: !Gps.present ? qsTr("Kein GPS")
                 : Gps.satellitesInView > 0 ? qsTr("GPS sucht · %1 Sat.").arg(Gps.satellitesInView) : qsTr("GPS sucht")
            color: Gps.present ? Theme.dim : Theme.red
            font.family: Theme.ui; font.pixelSize: 16
        }
    }

    // Fehler der Routenberechnung
    Rectangle {
        visible: root.navState === "error"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        width: errText.implicitWidth + 32; height: 40
        radius: Theme.radius
        color: Qt.rgba(0.02, 0.024, 0.024, 0.94)
        border.color: Theme.red
        Text {
            id: errText
            anchors.centerIn: parent
            text: Navigation.error
            color: Theme.text
            font.family: Theme.ui; font.pixelSize: 17
        }
    }

    // Zentrieren, wenn die Karte verschoben wurde
    NavButton {
        visible: root.navMap !== null && !root.navMap.follow && Gps.fix
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        boxed: true
        icon: "recenter"
        onClicked: {
            overviewTimer.stop()
            if (root.navMap)
                root.navMap.recenter()
        }
    }

    SearchPanel {
        id: search
        anchors.fill: parent
        onPicked: (place) => root.navigate(place)
        onHomeSaved: (name) => root.toast("house", qsTr("Zuhause gespeichert"), name)
    }

    function navigate(place) {
        Navigation.navigateTo(place.lat, place.lon, place.name)
        // letzte Ziele merken (max. 8, ohne Doppelte)
        const detail = place.detail || ""
        let recent = []
        try {
            const parsed = JSON.parse(Settings.navRecent)
            if (Array.isArray(parsed))
                recent = parsed
        } catch (e) {}
        recent = recent.filter(r => r && (r.name !== place.name || (r.detail || "") !== detail))
        recent.unshift({ name: place.name, detail: detail, lat: place.lat, lon: place.lon })
        Settings.navRecent = JSON.stringify(recent.slice(0, 8))
    }
    function openSearch(text) { search.open(text) }
    function goHome() {
        if (Settings.homeName !== "")
            Navigation.navigateTo(Settings.homeLat, Settings.homeLon, qsTr("Zuhause"))
    }
}
