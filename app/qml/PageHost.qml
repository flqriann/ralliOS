import QtQuick

// Rahmen für eine Seite: blendet beim Wechsel weich über (leichtes Zoomen).
// Die Seite darin kann "active" für eigene, gestaffelte Animationen nutzen.
Item {
    id: root
    property bool active: false

    visible: opacity > 0
    opacity: active ? 1 : 0
    scale: active ? 1 : 0.985
    enabled: active

    Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutQuint } }
}
