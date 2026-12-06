import QtQuick
import QtQuick.Shapes
import Ralliart.Backend

// Untere Touch-Leiste wie in der Vorlage: je drei schräge Segmente links und
// rechts, in der Mitte das Mitsubishi-Logo. Nur Funktionen ohne Fahrzeugbezug.
Item {
    id: root
    signal action(string id)
    property string page

    height: Theme.bottomHeight

    readonly property int slant: 14
    readonly property int segGap: 5
    readonly property int centerWidth: 290
    readonly property real segWidth: (width - centerWidth - 2 * segGap - 4 * segGap) / 6

    readonly property var leftItems: [
        { id: "nav",    icon: "navigation", label: qsTr("NAVI"), active: page === "nav" || Navigation.state === "active" },
        { id: "aa",     icon: "aa",         label: qsTr("AUTO") },
        { id: "camera", icon: "camera",     label: qsTr("KAMERA") },
    ]
    readonly property var rightItems: [
        { id: "eq",    icon: "eq",                                  label: qsTr("KLANG"), active: page === "eq" },
        { id: "night", icon: System.night ? "moon" : "sun",         label: System.night ? qsTr("NACHT") : qsTr("TAG") },
        { id: "mute",  icon: Volume.muted ? "mute" : "volume",      label: Volume.muted ? qsTr("STUMM") : qsTr("TON"), active: Volume.muted },
    ]

    // Segment: Viereck mit schrägen Kanten (lt/rt = Versatz oben links/rechts)
    component Segment: Item {
        id: seg
        property real lt: 0
        property real rt: 0
        property string iconName
        property string label
        property bool active: false
        signal clicked()

        Shape {
            anchors.fill: parent
            ShapePath {
                strokeColor: Theme.lineStrong
                strokeWidth: 1
                fillColor: tap.pressed ? Theme.panelHi : Theme.panel
                startX: seg.lt; startY: 0.5
                PathLine { x: seg.width + seg.rt; y: 0.5 }
                PathLine { x: seg.width; y: seg.height - 0.5 }
                PathLine { x: 0; y: seg.height - 0.5 }
                PathLine { x: seg.lt; y: 0.5 }
            }
        }
        Column {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: (seg.lt + seg.rt) / 4
            spacing: 6
            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: seg.iconName; size: 24
                color: seg.active ? Theme.red : Theme.text
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: seg.label
                color: seg.active ? Theme.red : Theme.dim
                font.family: Theme.ui; font.pixelSize: 13; font.weight: Font.Medium
                font.letterSpacing: 0.8
            }
        }
        scale: tap.pressed ? 0.97 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast } }
        MouseArea { id: tap; anchors.fill: parent; onClicked: seg.clicked() }
    }

    Row {
        anchors.fill: parent
        spacing: root.segGap

        Repeater {
            model: root.leftItems
            Segment {
                required property var modelData
                required property int index
                width: root.segWidth; height: root.height
                // äußere Kante gerade, innere Kanten schräg (wie in der Vorlage)
                lt: index === 0 ? 0 : root.slant
                rt: root.slant
                iconName: modelData.icon; label: modelData.label
                active: modelData.active === true
                onClicked: root.action(modelData.id)
            }
        }

        // Mitte: Mitsubishi-Logo
        Item {
            width: root.centerWidth; height: root.height
            Segment { anchors.fill: parent; lt: root.slant; rt: -root.slant; enabled: false }
            Image {
                anchors.centerIn: parent
                source: Theme.image("MitsubishiMotors.svg")
                sourceSize.height: 56
                height: 56
                fillMode: Image.PreserveAspectFit
                smooth: true
                scale: logoTap.pressed ? 0.92 : 1
                Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
            }
            // Logo = immer zurück zur Startseite (auch aus Android Auto)
            MouseArea { id: logoTap; anchors.fill: parent; onClicked: root.action("home") }
        }

        Repeater {
            model: root.rightItems
            Segment {
                required property var modelData
                required property int index
                width: root.segWidth; height: root.height
                lt: -root.slant
                rt: index === 2 ? 0 : -root.slant
                iconName: modelData.icon; label: modelData.label
                active: modelData.active === true
                onClicked: root.action(modelData.id)
            }
        }
    }
}
