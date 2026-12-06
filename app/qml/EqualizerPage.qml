import QtQuick
import QtQuick.Effects
import Ralliart.Backend

// 10-Band-Equalizer mit Vorgaben
Card {
    id: root
    property bool active: true
    revealed: active
    x: Theme.margin
    width: parent ? parent.width - 2 * Theme.margin : 0
    height: parent ? parent.height : 0

    SectionLabel { x: 34; y: 38; text: qsTr("Equalizer") }

    Row {
        anchors.right: parent.right; anchors.rightMargin: 34
        y: 26
        spacing: 10
        Repeater {
            model: Equalizer.presets
            Chip {
                required property string modelData
                selectable: true
                height: 40
                text: modelData
                checked: Equalizer.preset === modelData
                onClicked: Equalizer.applyPreset(modelData)
            }
        }
    }

    Row {
        id: bands
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: 34; anchors.rightMargin: 34
        y: 96
        height: parent.height - y - 30
        readonly property real bandWidth: width / 10

        Repeater {
            model: 10
            Item {
                id: band
                required property int index
                readonly property real gain: Equalizer.gains[index] || 0
                width: bands.bandWidth; height: bands.height

                Text {
                    id: dbLabel
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: (band.gain > 0 ? "+" : "") + band.gain + " dB"
                    color: Theme.dim
                    font.family: Theme.ui; font.pixelSize: 15
                }

                Item {
                    id: track
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: dbLabel.bottom; anchors.topMargin: 12
                    anchors.bottom: hzLabel.top; anchors.bottomMargin: 14
                    width: 6
                    // ±12 dB -> 0..1 (oben = +12)
                    readonly property real pos: 0.5 - band.gain / 24

                    Rectangle { anchors.fill: parent; radius: 3; color: Qt.rgba(1, 1, 1, 0.08) }
                    Rectangle { x: -10; width: 26; height: 1; y: parent.height / 2; color: Qt.rgba(1, 1, 1, 0.15) }
                    // gleitet bei Vorgaben, folgt beim Ziehen direkt dem Finger
                    property real shown: pos
                    Behavior on shown { enabled: !knobArea.pressed; NumberAnimation { duration: 520; easing.type: Easing.OutQuint } }
                    Rectangle {
                        width: parent.width; radius: 3
                        y: Math.min(track.shown, 0.5) * parent.height
                        height: Math.abs(0.5 - track.shown) * parent.height
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: Theme.redGlow }
                            GradientStop { position: 1.0; color: Theme.redDark }
                        }
                    }
                    Rectangle {
                        width: 30; height: 30; radius: 15
                        x: -12
                        y: track.shown * parent.height - 15
                        scale: knobArea.pressed ? 1.2 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutBack } }
                        color: "#f2f2f2"
                        border.color: Theme.red; border.width: 4
                        layer.enabled: root.visible
                        layer.effect: MultiEffect {
                            shadowEnabled: true; shadowColor: Theme.red; shadowOpacity: 0.6
                            shadowBlur: 0.6; shadowHorizontalOffset: 0; shadowVerticalOffset: 0; blurMax: 16
                        }
                    }
                    MouseArea {
                        id: knobArea
                        anchors.fill: parent
                        anchors.leftMargin: -30; anchors.rightMargin: -30
                        anchors.topMargin: -15; anchors.bottomMargin: -15
                        preventStealing: true
                        function update(my) {
                            const r = Math.max(0, Math.min(1, (my - 15) / track.height))
                            Equalizer.setGain(band.index, (0.5 - r) * 24)
                        }
                        onPressed: (mouse) => update(mouse.y)
                        onPositionChanged: (mouse) => update(mouse.y)
                    }
                }

                Text {
                    id: hzLabel
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    text: Equalizer.bandLabels[band.index]
                    color: Theme.text
                    font.family: Theme.display; font.pixelSize: 16
                }
            }
        }
    }
}
