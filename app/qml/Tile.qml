import QtQuick

// Kachel wie in der Vorlage: dunkle Fläche, feiner Rand, kleiner Radius,
// Titel oben links (Großbuchstaben) mit optionalem Untertitel.
// Optional ein Hintergrundbild (nie verzerrt) mit Abdunklung zur Textseite.
Rectangle {
    id: root
    property string title
    property string subtitle
    property url background
    property real backgroundDim: 0.35       // zusätzliche Abdunklung des Bildes
    property bool pressable: true
    default property alias content: body.data
    signal clicked()

    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.line
    clip: true
    scale: area.pressed ? 0.985 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

    Image {
        id: bg
        anchors.fill: parent
        anchors.margins: 1
        visible: root.background.toString() !== ""
        source: root.background
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        smooth: true
    }
    // Abdunklung: oben links am stärksten, damit der Titel lesbar bleibt
    Rectangle {
        anchors.fill: bg
        visible: bg.visible
        gradient: Gradient {
            orientation: Gradient.Vertical
            GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.55 + root.backgroundDim * 0.3) }
            GradientStop { position: 0.5; color: Qt.rgba(0, 0, 0, root.backgroundDim) }
            GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, root.backgroundDim * 0.6) }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        enabled: root.pressable
        onClicked: root.clicked()
    }

    Item {
        id: body
        anchors.fill: parent
    }

    Column {
        x: 14; y: 12
        spacing: 2
        visible: root.title !== ""
        Text {
            text: root.title
            color: Theme.text
            font.family: Theme.ui; font.pixelSize: 17; font.weight: Font.Medium
            font.capitalization: Font.AllUppercase
        }
        Text {
            visible: root.subtitle !== ""
            text: root.subtitle
            color: Theme.dim
            font.family: Theme.ui; font.pixelSize: 14
        }
    }
}
