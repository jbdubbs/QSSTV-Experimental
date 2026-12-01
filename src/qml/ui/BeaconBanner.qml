import QtQuick
import QSSTV

// While WA8LMF Beacon Mode runs: the countdown (or what went wrong) and its three buttons
Rectangle {
    id: banner
    objectName: "beaconBanner"
    implicitHeight: content.implicitHeight + 16
    radius: 12
    color: TxController.beaconError ? Theme.warnContainer : Theme.goodContainer
    readonly property color ink: TxController.beaconError ? Theme.warn : Theme.good
    Column {
        id: content
        anchors.fill: parent; anchors.margins: 8; anchors.leftMargin: 14; anchors.rightMargin: 8
        spacing: 2
        Row {
            width: parent.width
            spacing: 10
            Icon { anchors.verticalCenter: parent.verticalCenter; path: Icons.beacon; color: banner.ink }
            Text {
                width: parent.width - 34
                anchors.verticalCenter: parent.verticalCenter
                text: TxController.beaconText !== "" ? TxController.beaconText : qsTr("WA8LMF Beacon Mode")
                color: Theme.surfaceOn; font.pixelSize: Theme.sp(14); wrapMode: Text.WordWrap
            }
        }
        Row {
            layoutDirection: Qt.RightToLeft
            width: parent.width
            Repeater {
                model: [
                    { name: qsTr("Stop"), act: 0 },
                    { name: qsTr("Send now"), act: 1 },
                    { name: TxController.beaconPaused ? qsTr("Resume") : qsTr("Pause"), act: 2 }
                ]
                delegate: Item {
                    required property var modelData
                    width: label.implicitWidth + 24; height: Theme.tap
                    Text {
                        id: label
                        anchors.centerIn: parent
                        text: modelData.name; color: Theme.primary; font.pixelSize: Theme.sp(14); font.weight: Font.Medium
                    }
                    function act() {
                        if (modelData.act === 0) TxController.stopBeacon()
                        else if (modelData.act === 1) TxController.beaconNow()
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
