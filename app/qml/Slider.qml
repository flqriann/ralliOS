import QtQuick

// Horizontaler Regler. Der Wert wird nicht selbst gesetzt: "moved" melden,
// der Aufrufer schreibt die Einstellung und die Bindung an "value" bleibt erhalten.
Item {
    id: root
    property real from: 0
    property real to: 100
    property real value: 0
    property real stepSize: 1
    property string label
    property string iconName
    property string valueText: Math.round(value) + ""
    signal moved(real value)

    implicitHeight: 72
    implicitWidth: 300
    opacity: enabled ? 1 : 0.4

    readonly property real ratio: to === from ? 0 : Math.max(0, Math.min(1, (value - from) / (to - from)))

    Row {
        anchors.left: parent.left; anchors.top: parent.top
        spacing: 12
        Icon { visible: root.iconName !== ""; name: root.iconName; size: 20; color: Theme.dim }
        Text { text: root.label; color: Theme.text; font.family: Theme.ui; font.pixelSize: 19 }
    }
    Text {
        anchors.right: parent.right; anchors.top: parent.top
        text: root.valueText
        color: Theme.dim
        font.family: Theme.display
        font.pixelSize: 18
    }

    Item {
        id: track
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        height: 34
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width; height: 6; radius: 3
            color: Qt.rgba(1, 1, 1, 0.1)
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width * root.ratio; height: 6; radius: 3
            color: Theme.red
            Behavior on width { enabled: !drag.dragging; NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        }
        Rectangle {
            x: parent.width * root.ratio - width / 2
            scale: drag.dragging ? 1.25 : 1
            Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutBack } }
            Behavior on x { enabled: !drag.dragging; NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
            anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 28; radius: 14
            color: "#f2f2f2"
            border.color: Theme.red; border.width: 4
        }
        MouseArea {
            id: drag
            anchors.fill: parent
            anchors.margins: -12
            // Scrollen hat Vorrang: erst wenn der Finger klar waagrecht zieht,
            // gehört die Geste dem Regler; ein kurzes Tippen setzt den Wert.
            property real startX: 0
            property real startY: 0
            property bool dragging: false
            preventStealing: dragging
            function update(mx) {
                const r = track.width > 0 ? Math.max(0, Math.min(1, (mx - 12) / track.width)) : 0
                const v = Math.round((root.from + r * (root.to - root.from)) / root.stepSize) * root.stepSize
                if (v !== root.value)
                    root.moved(v)
            }
            onPressed: (mouse) => { startX = mouse.x; startY = mouse.y; dragging = false }
            onPositionChanged: (mouse) => {
                if (!dragging) {
                    const dx = Math.abs(mouse.x - startX), dy = Math.abs(mouse.y - startY)
                    if (dx < 12 || dx < dy * 1.5)
                        return
                    dragging = true
                }
                update(mouse.x)
            }
            onReleased: (mouse) => {
                if (!dragging && Math.abs(mouse.y - startY) < 12)
                    update(mouse.x)
                dragging = false
            }
            onCanceled: dragging = false
        }
    }
}
