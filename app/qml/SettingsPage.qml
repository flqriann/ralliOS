import QtQuick
import Ralliart.Backend

// Einstellungen: klare Fahrer-Einstellungen, einmalige Einbau-/Service-Optionen
// versteckt (5× auf die Versionszeile tippen).
Flickable {
    id: root
    property bool active: true
    property bool onlyDisplay: false
    property bool serviceUnlocked: false

    contentHeight: content.height + 24
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    pressDelay: 120   // Scrollen vor Tippen: Knöpfe reagieren erst, wenn der Finger ruht

    onActiveChanged: {
        if (!active) {
            serviceUnlocked = false
            versionTap.taps = 0
            versionTapReset.stop()
        }
    }

    // Gruppe als Karte mit Überschrift
    component Group: Card {
        id: group
        property string title
        default property alias items: column.data
        width: parent.width
        height: column.height + 74
        SectionLabel { x: 26; y: 26; text: group.title }
        Column {
            id: column
            x: 26; y: 56
            width: parent.width - 52
            spacing: 6
        }
    }

    // Auswahl aus Werten: [{label, value}]
    component Choice: Column {
        id: choice
        property string label
        property var options: []
        property var current
        signal chosen(var value)
        width: parent.width
        spacing: 10
        Text { text: choice.label; color: Theme.text; font.family: Theme.ui; font.pixelSize: 19 }
        Row {
            spacing: 10
            Repeater {
                model: choice.options
                Chip {
                    required property var modelData
                    selectable: true
                    height: 44
                    text: modelData.label
                    checked: modelData.value === choice.current
                    onClicked: choice.chosen(modelData.value)
                }
            }
        }
        Item { width: 1; height: 6 }
    }

    component Stepper: Row {
        id: stepper
        property string label
        property int step: 60
        spacing: 10
        RoundButton { size: 44; iconName: "minus"; onClicked: System.adjustClock(-stepper.step) }
        Text {
            width: 70
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: Text.AlignHCenter
            text: stepper.label
            color: Theme.dim
            font.family: Theme.ui; font.pixelSize: 17
        }
        RoundButton { size: 44; iconName: "plus"; onClicked: System.adjustClock(stepper.step) }
    }

    Column {
        id: content
        x: Theme.margin
        width: root.width - 2 * Theme.margin
        spacing: 16

        // ---- Anzeige -----------------------------------------------------------------
        Group {
            revealed: root.active
            revealDelay: 0
            title: qsTr("Anzeige")
            Slider {
                width: parent.width
                label: qsTr("Helligkeit Tag"); iconName: "sun"
                from: 5; to: 100; value: Settings.brightness; valueText: Math.round(value) + " %"
                enabled: System.backlightAvailable
                onMoved: (v) => Settings.brightness = v
            }
            Slider {
                width: parent.width
                label: qsTr("Helligkeit Nacht"); iconName: "moon"
                from: 5; to: 100; value: Settings.nightBrightness; valueText: Math.round(value) + " %"
                enabled: System.backlightAvailable
                onMoved: (v) => Settings.nightBrightness = v
            }
            Choice {
                label: qsTr("Nachtmodus")
                current: Settings.nightMode
                options: [
                    { label: qsTr("Automatisch"), value: "auto" },
                    { label: qsTr("Tag"), value: "day" },
                    { label: qsTr("Nacht"), value: "night" },
                ]
                onChosen: (v) => Settings.nightMode = v
            }
        }

        // ---- Klang & Ansagen ---------------------------------------------------------
        Group {
            revealed: root.active
            revealDelay: 60
            visible: !root.onlyDisplay
            title: qsTr("Klang")
            Slider {
                width: parent.width
                label: qsTr("Lautstärke"); iconName: "volume"
                from: 0; to: 100; value: Volume.volume
                onMoved: (v) => Volume.volume = v
            }
            Toggle {
                width: parent.width
                label: qsTr("Navigationsansagen"); iconName: "voice"
                checked: Settings.navVoice
                onToggled: (c) => Settings.navVoice = c
            }
            Choice {
                label: qsTr("Telefon-Audio")
                current: Settings.callAudioOnPhone
                options: [
                    { label: qsTr("Handy"), value: true },
                    { label: qsTr("Auto"), value: false },
                ]
                onChosen: (v) => Settings.callAudioOnPhone = v
            }
        }

        // ---- Android Auto ------------------------------------------------------------
        Group {
            revealed: root.active
            revealDelay: 120
            visible: !root.onlyDisplay
            title: "Android Auto"
            Toggle {
                width: parent.width
                label: qsTr("Kabellos"); iconName: "aa"
                checked: Settings.aaWireless
                onToggled: (c) => Settings.aaWireless = c
            }
            Toggle {
                width: parent.width
                label: qsTr("Automatisch öffnen")
                checked: Settings.autoStartAndroidAuto
                onToggled: (c) => Settings.autoStartAndroidAuto = c
            }
        }

        // ---- Uhrzeit -----------------------------------------------------------------
        Group {
            id: clockGroup
            visible: !root.onlyDisplay
            revealed: root.active
            revealDelay: 180
            title: qsTr("Uhrzeit")

            property var now: new Date()
            Timer {
                interval: 1000; running: root.visible; repeat: true; triggeredOnStart: true
                onTriggered: clockGroup.now = new Date()
            }
            Connections {
                target: System
                function onClockChanged() { clockGroup.now = new Date() }
            }

            Row {
                spacing: 18
                Text {
                    id: clockTime
                    text: Qt.formatTime(clockGroup.now, "HH:mm")
                    color: System.clockValid ? Theme.text : Theme.redGlow
                    font.family: Theme.display; font.pixelSize: 38; font.weight: Font.Medium
                }
                Text {
                    anchors.baseline: clockTime.baseline
                    text: System.clockValid ? clockGroup.now.toLocaleDateString(Qt.locale("de_DE"), "dddd, d. MMMM yyyy")
                                            : qsTr("nicht gestellt")
                    color: Theme.dim
                    font.family: Theme.ui; font.pixelSize: 19
                }
            }
            Row {
                spacing: 28
                topPadding: 6
                Stepper { label: qsTr("Stunde"); step: 3600 }
                Stepper { label: qsTr("Minute"); step: 60 }
                Stepper { label: qsTr("Tag"); step: 86400 }
            }
        }

        // ---- System ------------------------------------------------------------------
        Group {
            revealed: root.active
            revealDelay: 240
            visible: !root.onlyDisplay
            title: qsTr("System")
            Item {
                width: parent.width
                height: 48
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "RalliOS " + System.version
                    color: Theme.faint
                    font.family: Theme.ui; font.pixelSize: 16
                }
                MouseArea {
                    id: versionTap
                    property int taps: 0
                    anchors.fill: parent
                    onClicked: {
                        taps++
                        versionTapReset.restart()
                        if (taps >= 5) {
                            taps = 0
                            versionTapReset.stop()
                            root.serviceUnlocked = !root.serviceUnlocked
                        }
                    }
                }
                Timer { id: versionTapReset; interval: 2500; onTriggered: versionTap.taps = 0 }
            }
        }

        // ---- Versteckte Service-Konfiguration (5× auf Version tippen) ---------------
        Group {
            visible: !root.onlyDisplay && root.serviceUnlocked
            revealed: root.serviceUnlocked
            title: qsTr("Service")

            Choice {
                visible: Volume.outputs.length > 0
                label: qsTr("Audio-Ausgabe")
                current: Volume.output
                options: Volume.outputs.map(o => ({ label: o.name, value: o.id }))
                onChosen: (v) => Volume.setOutput(v)
            }
            Text {
                visible: Volume.outputs.length > 0 && Volume.output === "auto" && Volume.activeCard !== ""
                text: qsTr("Aktiv: %1").arg((Volume.outputs.find(o => o.id === Volume.activeCard) || { name: Volume.activeCard }).name)
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 17
                bottomPadding: 6
            }
            Choice {
                label: qsTr("Android Auto Auflösung")
                current: Settings.aaResolution
                options: [
                    { label: "800×480", value: "800x480" },
                    { label: "1280×720", value: "1280x720" },
                    { label: "1920×1080", value: "1920x1080" },
                ]
                onChosen: (v) => Settings.aaResolution = v
            }
            Slider {
                width: parent.width
                label: qsTr("Android Auto Skalierung")
                from: 100; to: 240; stepSize: 10; value: Settings.aaDpi; valueText: Math.round(value) + " dpi"
                onMoved: (v) => Settings.aaDpi = v
            }
            Toggle {
                width: parent.width
                label: qsTr("Rechtslenker")
                checked: Settings.rightHandDrive
                onToggled: (c) => Settings.rightHandDrive = c
            }
            Toggle {
                width: parent.width
                label: qsTr("Kamera spiegeln")
                checked: Settings.cameraMirror
                onToggled: (c) => Settings.cameraMirror = c
            }
            Choice {
                label: qsTr("Kamera-Norm")
                current: Settings.cameraNorm
                options: [
                    { label: qsTr("Auto"), value: "auto" },
                    { label: "PAL", value: "PAL" },
                    { label: "NTSC", value: "NTSC" },
                ]
                onChosen: (v) => Settings.cameraNorm = v
            }
            Slider {
                width: parent.width
                label: qsTr("Nachlauf Zündung")
                from: 0; to: 120; stepSize: 5; value: Settings.shutdownDelay; valueText: Math.round(value) + " s"
                onMoved: (v) => Settings.shutdownDelay = v
            }
            Text {
                topPadding: 6
                text: System.lanAddress !== ""
                      ? qsTr("LAN: %1 · ssh ralliart@ralliart.local").arg(System.lanAddress)
                      : qsTr("LAN: kein Kabel")
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 17
            }
            Text {
                visible: System.wifiApSsid !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("WLAN: %1 · PW: %2 · ssh ralliart@%3")
                          .arg(System.wifiApSsid)
                          .arg(System.wifiApPassphrase)
                          .arg(System.wifiApIp)
                color: Theme.dim
                font.family: Theme.ui; font.pixelSize: 17
            }
            Text {
                text: "CPU " + System.cpuTemperature.toFixed(0) + " °C"
                color: Theme.faint
                font.family: Theme.ui; font.pixelSize: 16
                bottomPadding: 10
            }
            Row {
                id: powerRow
                property string confirmAction: ""
                Timer { id: powerConfirmReset; interval: 3000; onTriggered: powerRow.confirmAction = "" }
                Connections {
                    target: root
                    function onActiveChanged() {
                        if (!root.active) {
                            powerConfirmReset.stop()
                            powerRow.confirmAction = ""
                        }
                    }
                    function onServiceUnlockedChanged() {
                        if (!root.serviceUnlocked) {
                            powerConfirmReset.stop()
                            powerRow.confirmAction = ""
                        }
                    }
                }
                spacing: 12
                PillButton {
                    text: powerRow.confirmAction === "reboot" ? qsTr("Sicher?") : qsTr("Neustart")
                    primary: powerRow.confirmAction === "reboot"
                    onClicked: {
                        if (powerRow.confirmAction === "reboot") {
                            powerConfirmReset.stop()
                            powerRow.confirmAction = ""
                            System.reboot()
                        } else {
                            powerRow.confirmAction = "reboot"
                            powerConfirmReset.restart()
                        }
                    }
                }
                PillButton {
                    text: powerRow.confirmAction === "poweroff" ? qsTr("Sicher?") : qsTr("Ausschalten")
                    iconName: "power"
                    primary: powerRow.confirmAction === "poweroff"
                    onClicked: {
                        if (powerRow.confirmAction === "poweroff") {
                            powerConfirmReset.stop()
                            powerRow.confirmAction = ""
                            System.powerOff()
                        } else {
                            powerRow.confirmAction = "poweroff"
                            powerConfirmReset.restart()
                        }
                    }
                }
            }
        }
    }
}
