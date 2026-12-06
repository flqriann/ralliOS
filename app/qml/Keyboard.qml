import QtQuick

// Bildschirmtastatur (deutsch, QWERTZ) für die Zielsuche
Item {
    id: root
    signal key(string text)
    signal backspace()
    signal enter()
    property bool upper: true   // erster Buchstabe groß

    readonly property var rows: [
        ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "ß"],
        ["q", "w", "e", "r", "t", "z", "u", "i", "o", "p", "ü"],
        ["a", "s", "d", "f", "g", "h", "j", "k", "l", "ö", "ä"],
        ["y", "x", "c", "v", "b", "n", "m", "-", "."]
    ]
    readonly property int keyGap: 4
    readonly property real keyW: (width - 10 * keyGap) / 11
    readonly property real keyH: (height - 4 * keyGap) / 5

    component Key: Rectangle {
        id: k
        property string label
        property string iconName
        property bool accent: false
        property bool repeatable: false
        signal tapped()
        width: root.keyW; height: root.keyH
        radius: Theme.radiusSmall
        onVisibleChanged: if (!visible) { repeatDelay.stop(); repeatTick.stop() }
        color: tap.pressed ? Theme.lineStrong : (accent ? Theme.red : Theme.panelHi)
        border.color: Theme.line
        Text {
            anchors.centerIn: parent
            visible: k.iconName === ""
            text: k.label
            color: Theme.text
            font.family: Theme.ui; font.pixelSize: 19
        }
        Icon {
            anchors.centerIn: parent
            visible: k.iconName !== ""
            name: k.iconName; size: 22; color: Theme.text
        }
        Timer {
            id: repeatDelay
            interval: 400
            onTriggered: repeatTick.start()
        }
        Timer {
            id: repeatTick
            interval: 75
            repeat: true
            onTriggered: k.tapped()
        }
        MouseArea {
            id: tap
            anchors.fill: parent
            anchors.margins: -2
            onPressed: {
                if (k.repeatable) {
                    k.tapped()
                    repeatDelay.restart()
                }
            }
            onReleased: {
                repeatDelay.stop()
                repeatTick.stop()
            }
            onCanceled: {
                repeatDelay.stop()
                repeatTick.stop()
            }
            onClicked: if (!k.repeatable) k.tapped()
        }
    }

    Column {
        anchors.fill: parent
        spacing: root.keyGap
        Repeater {
            model: root.rows
            Row {
                required property var modelData
                required property int index
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: root.keyGap
                Repeater {
                    model: parent.modelData
                    Key {
                        required property string modelData
                        label: root.upper && modelData.length === 1 && modelData !== "ß" ? modelData.toUpperCase() : modelData
                        onTapped: { root.key(label); root.upper = false }
                    }
                }
                // Löschen am Ende der letzten Buchstabenreihe
                Key {
                    visible: parent.index === 3
                    width: root.keyW * 2 + root.keyGap
                    iconName: "backspace"
                    repeatable: true
                    onTapped: root.backspace()
                }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: root.keyGap
            Key {
                width: root.keyW * 2 + root.keyGap
                label: root.upper ? "abc" : "ABC"
                onTapped: root.upper = !root.upper
            }
            Key {
                width: root.keyW * 6 + 5 * root.keyGap
                label: ""
                onTapped: { root.key(" "); root.upper = true }
            }
            Key {
                width: root.keyW * 3 + 2 * root.keyGap
                accent: true
                iconName: "search"
                onTapped: root.enter()
            }
        }
    }
}
