import QtQuick

// Schriftzug im Ralliart-Stil (kursiv, fett) mit Rallye-Streifen
Row {
    id: root
    property int size: 34
    spacing: size * 0.3

    RalliartStripes {
        height: root.size * 0.8
        anchors.verticalCenter: parent.verticalCenter
    }

    Text {
        text: "RALLIART"
        color: Theme.text
        font.family: Theme.display
        font.pixelSize: root.size
        font.bold: true
        font.italic: true
        font.letterSpacing: root.size * 0.06
        anchors.verticalCenter: parent.verticalCenter
    }
}
