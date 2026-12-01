import QtQuick
import QtQuick.Layouts
import QSSTV

// Transmit: pick a picture, check the mode and the time, press Send
Item {
    id: screen
    property bool wide: width >= 600 && width > height * 1.1
    property alias detailsOpen: details.open
    property alias modesOpen: modes.open
    property alias digitalOpen: digital.open
    property alias toolsOpen: tools.open
    property alias beaconOpen: beacon.open
    signal editProfiles()
    property alias templatesOpen: templates.open

    ModeStrip {
        id: strip
        x: Theme.margin; y: 2
        width: parent.width - 2 * Theme.margin
    }

    // Send, at the thumb. Narrow: the whole width at the foot, under everything. Wide (a phone on its side): in the right column, under the choices,
    // at the usual size of a button, and the picture column takes the rest of the height (#205)
    Item {
        id: sendBar
        objectName: "sendBar"
        x: screen.wide ? screen.width / 2 : 0
        width: screen.wide ? screen.width / 2 : screen.width
        anchors.bottom: parent.bottom
        height: screen.wide ? 8 + Theme.tap + 16 : 8 + 56 + 8
        // WA8LMF Beacon Mode (#160): while it runs the row is Send now (the beacon's picture at once, the interval starts again from it; its second line is
        // the countdown, or why a picture was not sent) with a yellow Pause (Resume while paused) and a red Stop beside it
        readonly property real keyWidth: 72
        readonly property real keysWidth: TxController.beaconRunning ? 2 * (keyWidth + 8) : 0
        function beaconStatus() {
            const t = TxController.beaconText.replace(/^WA8LMF Beacon Mode:?\s*/, "")
            return t.length > 0 ? t.charAt(0).toUpperCase() + t.slice(1) : ""
        }
        WideButton {
            id: sendButton
            objectName: "sendButton"
            x: Theme.margin; y: 8
            width: parent.width - 2 * Theme.margin - sendBar.keysWidth
            height: screen.wide ? Theme.tap : 56
            text: TxController.beaconRunning ? qsTr("Send now") : TxController.hasPicture ? qsTr("Send") : qsTr("Choose a picture first")
            detail: TxController.beaconRunning ? sendBar.beaconStatus() : ""
            icon: (TxController.beaconRunning || TxController.hasPicture) ? Icons.send : ""
            enabledLook: TxController.hasPicture || TxController.beaconRunning
            onClicked: TxController.send()
        }
        BeaconKey {
            objectName: "beaconPauseKey"
            visible: TxController.beaconRunning
            x: sendButton.x + sendButton.width + 8; y: sendButton.y
            width: sendBar.keyWidth; height: sendButton.height
            fill: "#f5c211"; ink: "#3d2a00"
            icon: TxController.beaconPaused ? Icons.play : Icons.pause
            label: TxController.beaconPaused ? qsTr("Resume the beacon") : qsTr("Pause the beacon")
            onClicked: TxController.pauseBeacon()
        }
        BeaconKey {
            objectName: "beaconStopKey"
            visible: TxController.beaconRunning
            x: sendButton.x + sendButton.width + 8 + sendBar.keyWidth + 8; y: sendButton.y
            width: sendBar.keyWidth; height: sendButton.height
            fill: "#c62828"; ink: "#ffffff"
            icon: Icons.stop
            label: qsTr("Stop the beacon")
            onClicked: TxController.stopBeacon()
        }
    }

    // narrow: everything one under the other, scrolling; wide: the picture at the left, the choices at the right (with Send under them)
    Item {
        id: body
        anchors.top: strip.bottom; anchors.topMargin: 6
        anchors.left: parent.left; anchors.right: parent.right
        anchors.bottom: screen.wide ? parent.bottom : sendBar.top

        Flickable {
            visible: !screen.wide
            anchors.fill: parent
            contentWidth: width
            contentHeight: narrowColumn.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: narrowColumn
                width: parent.width
                spacing: 4
                TxPictureBlock { width: parent.width; maxCanvasHeight: body.height * 0.4; onBeaconRequested: beacon.open = true }
                TxOptionsBlock { width: parent.width; onOpenDetails: details.open = true; onOpenTemplates: templates.open = true; onOpenModes: modes.open = true; onOpenDigital: digital.open = true }
            }
        }
        Item {
            visible: screen.wide
            anchors.fill: parent
            // the picture (with its framing) and the ways to get a picture: they scroll when the screen is too low for them (a phone on its side)
            Flickable {
                anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.bottomMargin: 16   // its foot 16 dp above the screen's, as the Send button's
                width: parent.width * 0.5
                contentWidth: width
                contentHeight: wideBlock.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                TxPictureBlock { id: wideBlock; width: parent.width; maxCanvasHeight: Math.max(150, body.height - 16 - wideBlock.belowHeight); onBeaconRequested: beacon.open = true }
            }
            Flickable {
                anchors.right: parent.right; anchors.top: parent.top
                height: parent.height - sendBar.height   // the choices scroll above the Send button (not an anchor: the bar is not a sibling)
                width: parent.width * 0.5
                contentWidth: width
                contentHeight: wideOptions.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                TxOptionsBlock { id: wideOptions; width: parent.width; onOpenDetails: details.open = true; onOpenTemplates: templates.open = true; onOpenModes: modes.open = true; onOpenDigital: digital.open = true }
            }
        }
    }
    ModeSheet { id: modes; onPicked: (m) => TxController.mode = m }
    DrmSheet { id: digital; onEditProfiles: { digital.open = false; screen.editProfiles() } }
    ToolsSheet { id: tools }
    BeaconSheet { id: beacon }
    DetailsSheet { id: details }
    TemplateSheet { id: templates; onNewTemplate: starters.open = true }
    StartersSheet { id: starters }
}
