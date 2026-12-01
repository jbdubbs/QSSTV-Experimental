import QtQuick
import QtQuick.Controls.Material
import QSSTV

// WA8LMF Beacon Mode (#160): what is sent again and again (the picture of the Transmit screen, or the live camera), and how often. Each picture goes out
// with the template, the mode and the details of this screen.
BottomSheet {
    id: sheet
    objectName: "beaconSheet"
    title: qsTr("WA8LMF Beacon Mode")
    property bool camera: false
    onOpenChanged: if (open) { camera = TxController.beaconCameraChosen; every.value = TxController.beaconMinutes }

    Column {
        width: parent.width
        spacing: 12
        Text {
            x: 24; width: parent.width - 48
            text: qsTr("Sends again and again, with the template, mode and details of this screen.")
            color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(14); wrapMode: Text.WordWrap
        }
        SegmentedTabs {
            x: 24; width: parent.width - 48
            visible: TxController.cameraAvailable
            model: [qsTr("This picture"), qsTr("Camera")]
            currentIndex: sheet.camera ? 1 : 0
            onPicked: (i) => sheet.camera = (i === 1)
        }
        Text {
            x: 24; width: parent.width - 48
            text: !TxController.cameraAvailable ? qsTr("The picture of this screen is sent each time.")
                  : sheet.camera ? qsTr("A new camera picture is taken each time. Keep the program open and the screen on.")
                  : qsTr("The picture of this screen is sent each time. You can change it, or the template, while the beacon runs.")
            color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(13); wrapMode: Text.WordWrap
        }
        Row {
            x: 24; spacing: 16
            Column {
                Text { text: qsTr("Every (minutes)"); color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(13) }
                ThemedSpinBox { id: every; objectName: "beaconEvery"; from: 1; to: 60; editable: true; value: 6; Accessible.name: qsTr("Minutes between pictures") }
            }
        }
        WideButton {
            objectName: "beaconStart"
            x: 24; width: parent.width - 48
            text: qsTr("Start the beacon"); icon: Icons.beacon
            enabledLook: sheet.camera || TxController.hasPicture
            onClicked: { every.commit(); TxController.startBeacon(every.value, sheet.camera && TxController.cameraAvailable); sheet.open = false }
        }
        Item { width: 1; height: 16 }
    }
}
