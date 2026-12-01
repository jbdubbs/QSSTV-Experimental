import QtQuick
import QSSTV

// While WA8LMF Beacon Mode runs: the countdown (or what went wrong) and its two buttons, on one line (on a phone on its side it shares the line of the
// SSTV / Digital switch, so that it takes almost no height); a long message wraps to a second line
Rectangle {
    id: banner
    objectName: "beaconBanner"
    implicitHeight: Math.max(40, line.implicitHeight + 12)
    radius: 12
    color: TxController.beaconError ? Theme.warnContainer : Theme.goodContainer
    readonly property color ink: TxController.beaconError ? Theme.warn : Theme.good
    Row {
        id: line
        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 4
        spacing: 8
        Icon { id: mark; anchors.verticalCenter: parent.verticalCenter; path: Icons.beacon; color: banner.ink }
        Text {
            width: Math.max(40, parent.width - mark.width - buttons.width - 2 * line.spacing)
            anchors.verticalCenter: parent.verticalCenter
            // the line is short on a phone on its side: "WA8LMF Beacon Mode" is the icon's name, so the words say "Beacon" (the whole text is the accessible name)
            text: TxController.beaconText !== "" ? TxController.beaconText.replace(/^WA8LMF Beacon Mode:?/, function(m) { return m.endsWith(":") ? "Beacon:" : "Beacon" }) : qsTr("WA8LMF Beacon Mode")
            color: Theme.surfaceOn; font.pixelSize: Theme.sp(13); wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight
        }
        Row {
            id: buttons
            anchors.verticalCenter: parent.verticalCenter
            Repeater {
                model: [
                    { name: TxController.beaconPaused ? qsTr("Resume") : qsTr("Pause"), act: 2 },
                    { name: qsTr("Stop"), act: 0 }
                ]
                delegate: Item {
                    required property var modelData
                    width: label.implicitWidth + 20; height: 32   // the touch area is the usual 48 dp (tapMargin)
                    Text {
                        id: label
                        anchors.centerIn: parent
                        text: modelData.name; color: Theme.primary; font.pixelSize: Theme.sp(14); font.weight: Font.Medium
                    }
                    function act() {
                        if (modelData.act === 0) TxController.stopBeacon()
                        else TxController.pauseBeacon()
                    }
                    TapHandler { margin: Theme.tapMargin(parent); onTapped: parent.act() }
                    Accessible.onPressAction: { act() }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name
                }
            }
        }
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: TxController.beaconText
}
