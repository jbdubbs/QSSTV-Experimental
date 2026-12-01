import QtQuick

// A short key beside Send now while the beacon runs: Pause (yellow, a play triangle while paused) and Stop (red)
Rectangle {
    id: key
    property string icon
    property color fill
    property color ink
    property string label
    signal clicked()
    implicitWidth: 72
    implicitHeight: 48
    radius: height / 2
    color: key.fill
    Icon { anchors.centerIn: parent; path: key.icon; color: key.ink; size: 26 }
    TapHandler { margin: Theme.tapMargin(parent); onTapped: key.clicked() }
    Accessible.onPressAction: { key.clicked() }
    Accessible.role: Accessible.Button
    Accessible.name: key.label
}
