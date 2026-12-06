pragma Singleton
import QtQuick

// Designsystem nach .claude/skills/ralliart-design/SKILL.md
// (Vorlage: docs/design/vorlage-home.png). Schwarz, Grau, Rot.
QtObject {
    // in Main.qml an System.night gebunden (Klemme 58 / Einstellung)
    property bool night: false

    // ---- Farben (aus der Vorlage ausgelesen) ----------------------------------
    readonly property color bg:         "#020303"
    readonly property color panel:      "#0b0d0e"
    readonly property color panelHi:    "#1c1f21"   // gedrückt / ausgewählt
    readonly property color line:       "#2e3134"
    readonly property color lineStrong: "#5a5d60"
    readonly property color text:       night ? "#e0e0e0" : "#ffffff"
    readonly property color dim:        "#b9bbbe"
    readonly property color faint:      "#7a7d80"
    readonly property color red:        night ? "#b8001a" : "#e51819"
    readonly property color redLogo:    "#ee1d23"
    readonly property color redDark:    "#5c000b"
    readonly property color ok:         "#5ec56f"   // nur Ankunftszeit / Verbindung
    readonly property color route:      "#65dbff"   // nur Routenlinie

    // Alte Namen, solange noch Seiten darauf zugreifen
    readonly property color card:    panel
    readonly property color cardHi:  panelHi
    readonly property color redGlow: "#ff2a3d"
    readonly property color redSoft: Qt.rgba(0.9, 0.09, 0.1, 0.14)

    // ---- Schrift: nur Inter ---------------------------------------------------
    readonly property string ui: "Inter"
    readonly property string display: "Inter"

    // ---- Bewegung --------------------------------------------------------------
    readonly property int fast: 160
    readonly property int normal: 280
    readonly property int slow: 480

    // ---- Maße (1024 × 600) -----------------------------------------------------
    readonly property int radius: 8
    readonly property int radiusSmall: 6
    readonly property int gap: 6
    readonly property int margin: 16
    readonly property int topHeight: 64
    readonly property int navWidth: 84
    readonly property int bottomHeight: 84

    // Icons: zuerst die des Nutzers (assets/images/Symbole), sonst assets/icons
    readonly property var userIcons: ({
        home: "images/Symbole/Home",
        music: "images/Symbole/Musik",
        phone: "images/Symbole/Telefon",
        settings: "images/Symbole/Einstellungen",
        bluetooth: "images/Symbole/Bluetooth",
        volume: "images/Symbole/Lautstaerke",
        moon: "images/Symbole/Wetter/Mond",
        sun: "images/Symbole/Wetter/Sonne"
    })
    function icon(name, color) {
        const c = (color === undefined ? "#ffffff" : color.toString()).replace("#", "")
        return "image://icon/" + (userIcons[name] || ("icons/" + name)) + "/" + c
    }
    function image(file) { return Qt.resolvedUrl("../assets/images/" + file) }
    function pad2(n) { return n < 10 ? "0" + n : "" + n }
    // Navigation: "350 m", "1,2 km", "86 km"
    function formatDistance(m) {
        if (m < 1000) {
            const step = m < 100 ? 10 : 50
            return Math.max(0, Math.round(m / step) * step) + " m"
        }
        const km = m / 1000
        return (km < 10 ? km.toFixed(1).replace(".", ",") : Math.round(km)) + " km"
    }
    // "8 min", "1 h 55 min"
    function formatDuration(s) {
        const min = Math.max(1, Math.round(s / 60))
        if (min < 60)
            return min + " min"
        return Math.floor(min / 60) + " h " + (min % 60) + " min"
    }
    function formatTime(ms) {
        const s = Math.max(0, Math.floor(ms / 1000))
        return Math.floor(s / 60) + ":" + pad2(s % 60)
    }
}
