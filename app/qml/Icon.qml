import QtQuick

// SVG-Icon aus assets/icons, beliebig einfärbbar
Image {
    property string name
    property int size: 28
    property color color: Theme.text
    source: name ? Theme.icon(name, color) : ""
    width: size; height: size
    sourceSize.width: size * 2; sourceSize.height: size * 2   // scharf auch bei Skalierung
    fillMode: Image.PreserveAspectFit
    smooth: true
    asynchronous: false
}
