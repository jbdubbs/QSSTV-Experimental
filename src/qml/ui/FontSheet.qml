import QtQuick
import QSSTV

// The fonts of the phone, each name in its own letters; the one in use is ticked (the template editor and the waterfall text use it). picked(family) says
// which one was tapped; the sheet is the caller's to close
BottomSheet {
    id: sheet
    title: qsTr("Font")
    property string current                // the family in use
    property string note                   // a warning over the list, for a font that is not on this phone
    property var families: []
    readonly property string currentKey: current.toLowerCase()
    signal picked(string family)
    onOpenChanged: {
        if (!open) return
        families = TemplateEditor.fontFamilies()
        Qt.callLater(function() { const i = families.findIndex(f => f.name.toLowerCase() === currentKey); if (i >= 0) fontList.positionViewAtIndex(i, ListView.Center); else fontList.positionViewAtBeginning() })
    }
    Text {
        visible: sheet.note !== ""
        width: parent.width; leftPadding: 24; rightPadding: 24; bottomPadding: 10; wrapMode: Text.WordWrap
        text: sheet.note
        color: Theme.warn; font.pixelSize: Theme.sp(13)
    }
    ListView {
        id: fontList
        objectName: "fontList"
        width: parent.width; height: Math.min(contentHeight, sheet.parent.height * 0.55)
        clip: true
        model: sheet.families
        // the fonts made for other scripts come last, under their own heading
        section.property: "other"
        section.delegate: Item {   // (no heading over the first group: no height, and clipped, since the view makes the root item visible itself)
            required property string section
            width: fontList.width; height: section === "true" ? moreLabel.implicitHeight : 0
            clip: true
            Text {
                id: moreLabel
                width: parent.width
                text: qsTr("More fonts"); color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(13)
                leftPadding: 24; topPadding: 12; bottomPadding: 4
            }
        }
        delegate: Item {
            id: fontItem
            required property var modelData
            readonly property string family: modelData.name
            readonly property bool chosen: family.toLowerCase() === sheet.currentKey
            width: fontList.width; height: 56
            Rectangle { anchors.fill: parent; color: Theme.primaryContainer; visible: fontItem.chosen }
            Text {
                anchors.left: parent.left; anchors.leftMargin: 24
                anchors.right: fontTick.left; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: fontItem.family; font.family: fontItem.family; elide: Text.ElideRight
                color: Theme.surfaceOn; font.pixelSize: Theme.sp(18)
            }
            Icon { id: fontTick; visible: fontItem.chosen; path: Icons.check; color: Theme.primary
                   anchors.right: parent.right; anchors.rightMargin: 24; anchors.verticalCenter: parent.verticalCenter }
            TapHandler { onTapped: sheet.picked(fontItem.family) }
            Accessible.role: Accessible.RadioButton
            Accessible.name: family
            Accessible.checked: chosen
            Accessible.onPressAction: sheet.picked(family)
        }
    }
}
