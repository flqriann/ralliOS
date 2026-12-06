import QtQuick
import Ralliart.Backend

// Anrufanzeige: wer ruft an + Knöpfe wie am Handy.
// Ton läuft standardmäßig über das Handy (kein Mikrofon am Pi).
Rectangle {
    id: root
    readonly property string callState: Calls.state
    readonly property bool incoming: callState === "incoming"
    readonly property string title: Calls.name !== "" ? Calls.name : (Calls.number !== "" ? Calls.number : qsTr("Unbekannt"))
    property bool keypad: false
    property string dialed: ""

    color: Theme.bg
    opacity: 0
    Component.onCompleted: opacity = 1
    Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

    MouseArea { anchors.fill: parent }   // Eingaben darunter blockieren

    onCallStateChanged: if (callState !== "active") { keypad = false; dialed = "" }

    function initials(text) {
        const words = text.split(" ").filter(w => w.length > 0 && /[A-Za-zÄÖÜäöü]/.test(w[0]))
        if (words.length === 0) return ""
        return (words[0][0] + (words.length > 1 ? words[words.length - 1][0] : "")).toUpperCase()
    }

    function formatDuration(s) {
        const m = Math.floor(s / 60)
        return (m < 10 ? "0" + m : m) + ":" + Theme.pad2(s % 60)
    }

    // ---- Anrufer ------------------------------------------------------------------
    Column {
        id: caller
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.keypad ? 28 : parent.height * 0.12
        Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        spacing: 14

        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 128; height: 128
            visible: !root.keypad

            // pulsierender Ring beim Klingeln
            Rectangle {
                id: pulse
                visible: root.incoming
                anchors.centerIn: parent
                width: parent.width; height: width; radius: width / 2
                color: "transparent"
                border.color: Theme.red; border.width: 3
                opacity: 0
                SequentialAnimation on scale {
                    running: root.incoming
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 1.45; duration: 1100; easing.type: Easing.OutCubic }
                    PauseAnimation { duration: 200 }
                }
                SequentialAnimation on opacity {
                    running: root.incoming
                    loops: Animation.Infinite
                    NumberAnimation { from: 0.8; to: 0; duration: 1100; easing.type: Easing.OutCubic }
                    PauseAnimation { duration: 200 }
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Theme.panelHi
                border.color: root.incoming ? Theme.red : Theme.lineStrong
                border.width: 3
                Text {
                    anchors.centerIn: parent
                    visible: text !== ""
                    text: root.initials(Calls.name)
                    color: Theme.text
                    font.family: Theme.display; font.pixelSize: 46; font.weight: Font.Medium
                }
                Icon {
                    anchors.centerIn: parent
                    visible: root.initials(Calls.name) === ""
                    name: "phone"; size: 52; color: Theme.dim
                }
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, root.width - 80)
            elide: Text.ElideRight
            text: root.title
            color: Theme.text
            font.family: Theme.display; font.pixelSize: root.keypad ? 28 : 40; font.weight: Font.Medium
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: Calls.name !== "" && Calls.number !== "" && !root.keypad
            text: Calls.number
            color: Theme.dim
            font.family: Theme.ui; font.pixelSize: 21
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: root.width - 80
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideLeft
            text: root.keypad && root.dialed !== "" ? root.dialed
                : root.callState === "incoming" ? qsTr("Eingehender Anruf")
                : root.callState === "dialing" ? qsTr("Ruft an …")
                : root.callState === "alerting" ? qsTr("Klingelt …")
                : root.callState === "held" ? qsTr("Gehalten")
                : root.formatDuration(Calls.duration)
            color: root.incoming ? Theme.redGlow : (root.keypad ? Theme.text : Theme.dim)
            font.family: Theme.ui; font.pixelSize: root.keypad ? 26 : 22
            font.letterSpacing: root.keypad ? 4 : 0
        }
    }

    // ---- Tastenfeld (Töne an die Gegenstelle, z. B. Hotline) -----------------------
    Grid {
        id: pad
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: caller.bottom; anchors.topMargin: 18
        visible: root.keypad
        columns: 3
        columnSpacing: 18; rowSpacing: 10
        Repeater {
            model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#"]
            Rectangle {
                id: key
                required property string modelData
                width: 86; height: 52; radius: 26
                color: keyArea.pressed ? Theme.panelHi : Theme.panel
                border.color: Theme.line
                Text {
                    anchors.centerIn: parent
                    text: key.modelData
                    color: Theme.text
                    font.family: Theme.display; font.pixelSize: 26
                }
                MouseArea {
                    id: keyArea
                    anchors.fill: parent
                    onClicked: {
                        root.dialed = (root.dialed + key.modelData).slice(-24)
                        Calls.sendDigit(key.modelData)
                    }
                }
            }
        }
    }

    // ---- Knöpfe ---------------------------------------------------------------------------
    component CallButton: Column {
        id: btn
        property string iconName
        property color fill: Theme.panelHi
        property string label
        property bool checked: false
        signal clicked()
        spacing: 8
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 78; height: 78; radius: 39
            color: btnArea.pressed ? Qt.darker(btn.fill, 1.4) : (btn.checked ? Theme.text : btn.fill)
            border.color: btn.fill === Theme.panelHi ? Theme.lineStrong : "transparent"
            border.width: 1
            scale: btnArea.pressed ? 0.92 : 1
            Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
            Icon {
                anchors.centerIn: parent
                name: btn.iconName; size: 34
                color: btn.checked ? Theme.bg : "#ffffff"
            }
            MouseArea { id: btnArea; anchors.fill: parent; anchors.margins: -8; onClicked: btn.clicked() }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: btn.label
            color: Theme.dim
            font.family: Theme.ui; font.pixelSize: 17
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: root.keypad ? 18 : 48
        spacing: root.incoming ? 180 : 56

        CallButton {
            visible: root.incoming
            iconName: "phone-hangup"; fill: Theme.red; label: qsTr("Ablehnen")
            onClicked: Calls.hangup()
        }
        CallButton {
            visible: root.incoming
            iconName: "phone"; fill: Theme.ok; label: qsTr("Annehmen")
            onClicked: Calls.answer()
        }

        CallButton {
            visible: !root.incoming
            iconName: "keypad"; label: qsTr("Tasten")
            checked: root.keypad
            onClicked: root.keypad = !root.keypad
        }
        CallButton {
            visible: !root.incoming
            iconName: Calls.audioOnPhone ? "smartphone" : "volume"
            label: Calls.audioOnPhone ? qsTr("Ton: Handy") : qsTr("Ton: Auto")
            onClicked: Calls.setAudioOnPhone(!Calls.audioOnPhone)
        }
        CallButton {
            visible: !root.incoming
            iconName: "phone-hangup"; fill: Theme.red; label: qsTr("Auflegen")
            onClicked: Calls.hangup()
        }
    }
}
