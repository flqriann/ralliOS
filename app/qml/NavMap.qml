import QtQuick
import Ralliart
import Ralliart.Backend

// Karte mit Fahrzeugpfeil. "follow": Karte folgt der Position (in Fahrtrichtung).
// Ziehen/Zoomen mit den Fingern beendet das Folgen, "Zentrieren" holt es zurück.
Item {
    id: root
    property bool active: true
    property bool follow: true
    property bool interactive: true
    property bool compact: false            // kleine Kachel auf der Startseite
    readonly property bool driving: Navigation.state === "active"
    readonly property alias view: map
    signal userInteracted()

    clip: true

    MapView {
        id: map
        anchors.fill: parent
        visible: available
        route: Navigation.routeShape
        destination: Navigation.destination
        focusRatio: root.follow && root.driving && !root.compact ? 0.68 : 0.5

        // Kamera folgt der Position (GPS kommt 1× pro Sekunde -> weich nachziehen)
        Binding on latitude { when: root.active && root.visible && root.follow && Gps.fix; value: Gps.latitude }
        Binding on longitude { when: root.active && root.visible && root.follow && Gps.fix; value: Gps.longitude }
        Binding on bearing { when: root.active && root.visible && root.follow && root.driving && !root.compact; value: Gps.heading }
        Binding on pitch { when: root.active && root.visible; value: root.follow && root.driving && !root.compact ? 45 : 0 }
        Binding on zoom {
            when: root.active && root.visible && root.follow
            value: root.compact ? 15
                 : !root.driving ? 16
                 : Gps.speedKmh > 90 ? 15 : Gps.speedKmh > 50 ? 15.8 : 16.6
        }
        Behavior on latitude { enabled: root.active && root.visible && root.follow; NumberAnimation { duration: 1000 } }
        Behavior on longitude { enabled: root.active && root.visible && root.follow; NumberAnimation { duration: 1000 } }
        Behavior on bearing { enabled: root.active && root.visible && root.follow; RotationAnimation { direction: RotationAnimation.Shortest; duration: 800 } }
        Behavior on zoom { enabled: root.active && root.visible && root.follow; NumberAnimation { duration: Theme.slow; easing.type: Easing.InOutQuad } }
        Behavior on pitch { enabled: root.active && root.visible; NumberAnimation { duration: Theme.slow; easing.type: Easing.InOutQuad } }
    }

    // ---- Fahrzeugpfeil ----------------------------------------------------------------
    Item {
        id: puck
        visible: Gps.fix && map.visible
        width: 34; height: 34
        // im Folgemodus genau am Fokuspunkt, sonst an der berechneten Stelle
        readonly property point at: root.follow ? map.focusPoint
                                    : (map.latitude, map.longitude, map.zoom, map.bearing, map.toScreen(Gps.latitude, Gps.longitude))
        x: at.x - width / 2
        y: at.y - height / 2
        rotation: Gps.heading - map.bearing
        Behavior on rotation { enabled: root.active && root.visible; RotationAnimation { direction: RotationAnimation.Shortest; duration: 600 } }

        Rectangle {
            anchors.centerIn: parent
            width: 34; height: 34; radius: 17
            color: Qt.rgba(0, 0, 0, 0.55)
            border.color: Theme.text; border.width: 2
        }
        Icon {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -1
            name: "position"; size: 18; color: Theme.red
        }
    }

    // ---- Gesten -----------------------------------------------------------------------
    DragHandler {
        enabled: root.interactive && map.visible
        target: null
        property point last
        onActiveChanged: if (active) { last = centroid.position; root.follow = false; root.userInteracted() }
        onCentroidChanged: {
            if (!active)
                return
            map.panBy(centroid.position.x - last.x, centroid.position.y - last.y)
            last = centroid.position
        }
    }
    PinchHandler {
        enabled: root.interactive && map.visible
        target: null
        property real startZoom
        onActiveChanged: if (active) { startZoom = map.zoom; root.follow = false; root.userInteracted() }
        onActiveScaleChanged: if (active) map.zoom = startZoom + Math.log(activeScale) / Math.LN2
    }

    // ---- ohne Kartendaten ---------------------------------------------------------------
    Rectangle {
        anchors.fill: parent
        visible: !map.visible
        color: Theme.panel
        Column {
            anchors.centerIn: parent
            spacing: 10
            Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "navigation"; size: 40; color: Theme.faint }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Keine Kartendaten")
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 18
            }
        }
    }

    function recenter() { follow = true }
}
