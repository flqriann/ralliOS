import QtQuick
import QtQuick.Effects

// Kurze Benachrichtigung oben in der Mitte ("Pixel 8 verbunden")
Item {
    id: root
    width: pill.width
    height: 56

    function show(iconName, title, subtitle, accent) {
        icon.name = iconName
        titleText.text = title
        subText.text = subtitle || ""
        root.accent = accent === undefined ? true : accent
        hideTimer.restart()
        if (!root.shown) {
            root.shown = true
        } else {
            bump.restart()
        }
    }

    property bool shown: false
    property bool accent: true
    visible: opacity > 0
    opacity: shown ? 1 : 0
    transform: Translate { id: slide; y: -30 }
    Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

    states: State { when: root.shown; PropertyChanges { target: slide; y: 0 } }
    transitions: Transition { NumberAnimation { target: slide; property: "y"; duration: 420; easing.type: Easing.OutQuint } }

    Timer { id: hideTimer; interval: 3200; onTriggered: root.shown = false }

    SequentialAnimation {
        id: bump
        NumberAnimation { target: pill; property: "scale"; to: 1.05; duration: 110; easing.type: Easing.OutCubic }
        NumberAnimation { target: pill; property: "scale"; to: 1.0; duration: 260; easing.type: Easing.OutBack }
    }

    Rectangle {
        id: pill
        anchors.centerIn: parent
        width: row.width + 40
        height: 56
        radius: 28
        color: Qt.rgba(0.08, 0.08, 0.09, 0.97)
        border.color: root.accent ? Qt.rgba(0.89, 0, 0.11, 0.6) : Theme.line
        layer.enabled: root.visible
        layer.effect: MultiEffect {
            shadowEnabled: true; shadowColor: "black"; shadowOpacity: 0.6
            shadowBlur: 1.0; shadowVerticalOffset: 8; shadowHorizontalOffset: 0; blurMax: 32
        }

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 12
            Rectangle {
                width: 34; height: 34; radius: 17
                anchors.verticalCenter: parent.verticalCenter
                color: root.accent ? Theme.red : Theme.cardHi
                Icon { id: icon; anchors.centerIn: parent; size: 18; color: "#ffffff" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    id: titleText
                    color: Theme.text
                    font.family: Theme.ui; font.pixelSize: 19; font.weight: Font.DemiBold
                }
                Text {
                    id: subText
                    visible: text !== ""
                    color: Theme.dim
                    font.family: Theme.ui; font.pixelSize: 16
                }
            }
        }
    }
}
