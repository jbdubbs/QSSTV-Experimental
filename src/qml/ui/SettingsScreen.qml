import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QSSTV

// The settings: a short overview with the current values, a page for each group, nothing to confirm (every change is kept at once).
Rectangle {
    id: screen
    color: Theme.surface
    visible: AppModel.settingsOpen
    z: 45
    property real topInset: 0
    property real bottomInset: 0
    property int page: 0          // 0 overview, 1 operator, 2 pictures, 3 position, 4 advanced, 5 audio and radio, 6 the radio list, 7 receive, 8 identification,
                                  // 9 calibration, 10 internet time, 11 radio time signal, 12 another SSTV station, 13 DRM profiles, 14 one profile, 15 frequencies, 16 appearance, 17 radio details
    onPageChanged: {
        if (page < 10 || page > 12) Calibration.leave()   // a measurement ends with its page, and the receiver listens again
        if (page === 5) SettingsController.rescanAdapters()   // an adapter may have been plugged in
        if (page !== 6) { search.text = ""; search.focus = false; Qt.inputMethod.hide() }   // the radio search is over
    }
    signal showAbout()
    MouseArea { anchors.fill: parent }
    readonly property var themeNames: [qsTr("Follow the phone"), qsTr("Light"), qsTr("Dark"), qsTr("Dim"), qsTr("Night")]

    function close() { AppModel.settingsOpen = false }
    // Back: one level up; true when the settings were showing
    function goBack() {
        if (!AppModel.settingsOpen) return false
        if (freqPage.dialogOpen) freqPage.closeDialog()
        else if (calOverview.dialogOpen) calOverview.closeDialog()
        else if (calSstv.dialogOpen) calSstv.closeDialog()
        else if (formatDialog.open) formatDialog.open = false
        else if (coordDialog.open) coordDialog.open = false
        else if (micDialog.open) micDialog.open = false
        else if (speakerDialog.open) speakerDialog.open = false
        else if (presetDialog.open) presetDialog.open = false
        else if (adapterDialog.open) adapterDialog.open = false
        else if (pttDialog.open) pttDialog.open = false
        else if (baudDialog.open) baudDialog.open = false
        else if (wfFontSheet.open) wfFontSheet.open = false
        else if (polarityDialog.open) polarityDialog.open = false
        else if (parityDialog.open) parityDialog.open = false
        else if (stopBitsDialog.open) stopBitsDialog.open = false
        else if (dataBitsDialog.open) dataBitsDialog.open = false
        else if (handshakeDialog.open) handshakeDialog.open = false
        else if (sensitivityDialog.open) sensitivityDialog.open = false
        else if (pictureFilterDialog.open) pictureFilterDialog.open = false
        else if (page === 6 || page === 17) page = 5
        else if (page === 7 || page === 8 || page === 9 || page === 13 || page === 15) page = 4
        else if (page === 14) page = 13
        else if (page >= 10 && page <= 12) page = 9
        else if (page !== 0) page = 0
        else close()
        return true
    }
    onVisibleChanged: { formatDialog.open = false; coordDialog.open = false; micDialog.open = false; speakerDialog.open = false; presetDialog.open = false; adapterDialog.open = false; pttDialog.open = false; baudDialog.open = false; sensitivityDialog.open = false; pictureFilterDialog.open = false; wfFontSheet.open = false; polarityDialog.open = false; parityDialog.open = false; stopBitsDialog.open = false; dataBitsDialog.open = false; handshakeDialog.open = false; if (visible) page = 0; else Calibration.leave() }
    function openFormat() { formatDialog.open = true }   // the screenshots
    function openWfFont() { wfFontSheet.open = true }   // the screenshots
    function openMic() { presetDialog.open = true }

    StackLayout {
        anchors.fill: parent
        currentIndex: screen.page

        // ---- overview ----
        SettingsPage {
            title: qsTr("Settings"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.close()
            PreferenceRow { icon: Icons.person; title: qsTr("Operator"); summary: SettingsController.operatorSummary; chevron: true; onClicked: screen.page = 1 }
            PreferenceRow { icon: Icons.volume; title: qsTr("Audio and radio"); summary: SettingsController.audioSummary; chevron: true; onClicked: screen.page = 5 }
            PreferenceRow { icon: Icons.pin; title: qsTr("Position"); summary: SettingsController.positionSummary; chevron: true; onClicked: screen.page = 3 }
            PreferenceRow { icon: Icons.image; title: qsTr("Pictures"); summary: SettingsController.picturesSummary; chevron: true; onClicked: screen.page = 2 }
            PreferenceRow { icon: Icons.palette; title: qsTr("Appearance"); summary: screen.themeNames[AppModel.theme]; chevron: true; onClicked: screen.page = 16 }
            PreferenceRow { icon: Icons.tune; title: qsTr("Advanced"); summary: qsTr("Modes, DRM, CW, waterfall text, frequencies"); chevron: true; onClicked: screen.page = 4 }
            Item { width: 1; height: 8 }
            PreferenceRow { icon: Icons.help; title: qsTr("Help and User's Guide"); onClicked: AppModel.openHelp() }
            PreferenceRow { icon: Icons.info; title: qsTr("About, licenses and source code"); summary: qsTr("Version %1").arg(AppModel.versionText); onClicked: { screen.close(); screen.showAbout() } }
        }

        // ---- operator ----
        SettingsPage {
            title: qsTr("Operator"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 0
            Text {
                width: parent.width; leftPadding: 24; rightPadding: 24; topPadding: 8; bottomPadding: 8
                text: qsTr("Your call sign goes on the pictures you send. You can leave it empty.")
                color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(14); wrapMode: Text.WordWrap
            }
            TextRow { label: qsTr("Call sign"); hint: qsTr("Call sign"); capitalization: Qt.ImhUppercaseOnly | Qt.ImhNoAutoUppercase
                      text: SettingsController.callsign; onCommitted: (t) => SettingsController.callsign = t }
            TextRow { label: qsTr("First name"); hint: qsTr("First name"); text: SettingsController.firstName; onCommitted: (t) => SettingsController.firstName = t }
            TextRow { label: qsTr("Last name"); hint: qsTr("Last name"); text: SettingsController.lastName; onCommitted: (t) => SettingsController.lastName = t }
            TextRow { label: qsTr("City"); hint: qsTr("City"); text: SettingsController.qth; onCommitted: (t) => SettingsController.qth = t }
            TextRow { label: qsTr("Grid square"); hint: qsTr("Grid square, for example CN87uo"); text: SettingsController.locator; onCommitted: (t) => SettingsController.locator = t }
            Text {
                width: parent.width; leftPadding: 24; rightPadding: 24; topPadding: 4; bottomPadding: 8
                text: qsTr("The grid square you type is what the %l macro of a template shows. The one worked out from the phone's position (%h) needs no typing.")
                color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(13); wrapMode: Text.WordWrap
            }
        }

        // ---- pictures ----
        SettingsPage {
            title: qsTr("Pictures"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 0
            PrefGroup { text: qsTr("Received pictures") }
            PreferenceRow {
                icon: Icons.image; title: qsTr("File format"); summary: SettingsController.imageFormat.toUpperCase(); chevron: true
                onClicked: formatDialog.open = true
            }
            PrefGroup { text: qsTr("Sent pictures") }
            PreferenceRow {
                icon: Icons.send; title: qsTr("Keep a copy of what I send"); summary: qsTr("In the Sent tab of the Gallery")
                checkable: true; checked: SettingsController.saveSent
                onToggled: (on) => SettingsController.saveSent = on
            }
        }

        // ---- position ----
        SettingsPage {
            title: qsTr("Position"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 0
            PreferenceRow {
                icon: Icons.pin; title: qsTr("Use the phone's position"); summary: qsTr("For the position on the picture. The system asks once.")
                checkable: true; checked: SettingsController.gpsOn
                onToggled: (on) => SettingsController.gpsOn = on
            }
            InlineBanner {
                visible: SettingsController.gpsState === 3
                x: 16; width: parent.width - 32
                text: SettingsController.gpsReason
                actionText: SettingsController.gpsReason.indexOf("may not") >= 0 ? qsTr("Allow") : ""
                onAction: AppModel.openAppSettings()
            }
            PreferenceRow {
                visible: SettingsController.gpsState === 2
                icon: Icons.pin; title: qsTr("Position now"); summary: SettingsController.positionText
            }
            PreferenceRow {
                visible: SettingsController.gpsState === 1
                icon: Icons.pin; title: qsTr("Position now"); summary: qsTr("Waiting for the phone to find where it is")
            }
            PreferenceRow {
                icon: Icons.pin; title: qsTr("Look up city and state"); summary: SettingsController.placeLookup ? qsTr("The position is sent to OpenStreetMap") : qsTr("Off: the position stays on the phone")
                checkable: true; checked: SettingsController.placeLookup; enabledRow: SettingsController.gpsOn
                onToggled: (on) => SettingsController.placeLookup = on
            }
            PreferenceRow {
                visible: SettingsController.placeLookup && SettingsController.gpsOn
                icon: Icons.pin; title: qsTr("Location now"); summary: SettingsController.placeSummary
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Coordinate format"); summary: SettingsController.coordFormat === 1 ? qsTr("Degrees and minutes (APRS)") : qsTr("Decimal degrees")
                chevron: true; enabledRow: SettingsController.gpsOn
                onClicked: coordDialog.open = true
            }
            PrefGroup { text: qsTr("Mic-E position burst") }
            PreferenceRow {
                icon: Icons.pin; title: qsTr("Send it after a transmission"); summary: qsTr("An APRS packet with your call sign and position, for an APRS receiver on the same channel. Needs a call sign and a position.")
                checkable: true; checked: SettingsController.miceOn
                onToggled: (on) => SettingsController.miceOn = on
            }
            PreferenceRow {
                visible: SettingsController.miceOn
                icon: Icons.tune; title: qsTr("Speed"); summary: SettingsController.miceBaud === 1 ? qsTr("300 baud, HF single sideband") : qsTr("1200 baud, VHF / UHF FM")
                chevron: true
                onClicked: miceBaudDialog.open = true
            }
            SliderRow {
                visible: SettingsController.miceOn
                title: qsTr("SSID"); from: 0; to: 15; stepSize: 1; value: SettingsController.miceSsid
                valueText: "-" + SettingsController.miceSsid
                onCommitted: (v) => SettingsController.miceSsid = v
            }
            PreferenceRow {
                visible: SettingsController.miceOn
                icon: Icons.tune; title: qsTr("Message"); summary: SettingsController.miceMessages[SettingsController.miceMessage]
                chevron: true
                onClicked: miceMessageDialog.open = true
            }
            PreferenceRow {
                visible: SettingsController.miceOn
                icon: Icons.tune; title: qsTr("Symbol"); summary: SettingsController.miceSymbolSummary
                chevron: true
                onClicked: miceSymbolDialog.open = true
            }
            TextRow {
                visible: SettingsController.miceOn
                label: qsTr("Symbol characters"); hint: qsTr("Two characters, for example /T"); capitalization: Qt.ImhNoAutoUppercase
                text: SettingsController.miceSymbolText
                onCommitted: (t) => SettingsController.miceSymbolText = t
            }
            TextRow {
                visible: SettingsController.miceOn
                label: qsTr("Path"); hint: qsTr("Path, none unless set, for example WIDE1-1"); capitalization: Qt.ImhUppercaseOnly | Qt.ImhNoAutoUppercase
                text: SettingsController.micePath
                onCommitted: (t) => SettingsController.micePath = t
            }
            PrefGroup { text: qsTr("APRS program") }
            PreferenceRow {
                icon: Icons.pin; title: qsTr("Send received positions on a KISS port"); summary: qsTr("An APRS program on this phone connects to it as a KISS TNC and gets the position that follows a received picture.")
                checkable: true; checked: SettingsController.kissOn
                onToggled: (on) => SettingsController.kissOn = on
            }
            TextRow {
                visible: SettingsController.kissOn
                label: qsTr("Port"); hint: qsTr("TCP port on 127.0.0.1"); capitalization: Qt.ImhDigitsOnly
                text: SettingsController.kissPort
                onCommitted: (t) => SettingsController.kissPort = t
            }
            PreferenceRow {
                visible: SettingsController.kissOn
                icon: Icons.tune; title: qsTr("Status"); summary: SettingsController.kissStatus
            }
            PreferenceRow {
                icon: Icons.pin; title: qsTr("Send received positions to AGWPE programs"); summary: qsTr("The same through the AGW packet engine interface, for programs such as YAAC and UI-View32.")
                checkable: true; checked: SettingsController.agwOn
                onToggled: (on) => SettingsController.agwOn = on
            }
            TextRow {
                visible: SettingsController.agwOn
                label: qsTr("AGWPE port"); hint: qsTr("TCP port on 127.0.0.1"); capitalization: Qt.ImhDigitsOnly
                text: SettingsController.agwPort
                onCommitted: (t) => SettingsController.agwPort = t
            }
            PreferenceRow {
                visible: SettingsController.agwOn
                icon: Icons.tune; title: qsTr("AGWPE status"); summary: SettingsController.agwStatus
            }
        }

        // ---- advanced ----
        SettingsPage {
            title: qsTr("Advanced"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 0
            PreferenceRow { icon: Icons.tune; title: qsTr("Receive"); summary: qsTr("Sensitivity, when a picture is kept"); chevron: true; onClicked: screen.page = 7 }
            PreferenceRow { icon: Icons.send; title: qsTr("Digital (DRM) profiles"); summary: DrmProfiles.summary; chevron: true; onClicked: screen.page = 13 }
            PreferenceRow { icon: Icons.mic; title: qsTr("CW and waterfall identification"); summary: qsTr("Text, speed, tone"); chevron: true; onClicked: screen.page = 8 }
            PreferenceRow { icon: Icons.pin; title: qsTr("Frequencies"); summary: Frequencies.summary; chevron: true; onClicked: screen.page = 15 }
            PreferenceRow { icon: Icons.volume; title: qsTr("Calibration"); summary: Calibration.summary; chevron: true; onClicked: screen.page = 9 }
            PreferenceRow { icon: Icons.image; title: qsTr("Templates"); summary: qsTr("Change them or make new ones in the Gallery"); chevron: true; onClicked: { AppModel.settingsOpen = false; GalleryModel.tab = 2; AppModel.screen = 2 } }
            PreferenceRow { objectName: "shareLogRow"; visible: SettingsController.logAvailable; icon: Icons.share; title: qsTr("Share log"); summary: qsTr("Send the program's log to the developer"); onClicked: SettingsController.shareLog() }
        }

        // ---- audio and radio ----
        SettingsPage {
            title: qsTr("Audio and radio"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 0
            PrefGroup { text: qsTr("Sound in") }
            PreferenceRow {
                icon: Icons.mic; title: qsTr("Microphone"); chevron: true
                summary: SettingsController.inputDevice === "default" ? qsTr("System default") : SettingsController.inputDevice
                onClicked: micDialog.open = true
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Microphone processing"); chevron: true
                summary: SettingsController.micPreset === 1 ? qsTr("Unprocessed") : SettingsController.micPreset === 2 ? qsTr("Voice recognition")
                       : SettingsController.micPreset === 3 ? qsTr("Standard") : qsTr("Automatic")
                onClicked: presetDialog.open = true
            }
            SliderRow {
                objectName: "rxGainRow"
                title: qsTr("Receive gain"); summary: qsTr("Raise it when the radio is quiet, lower it when it is loud. Kept for each input")
                from: -30; to: 30; stepSize: 1; value: SettingsController.rxGainDb
                valueText: (SettingsController.rxGainDb > 0 ? "+" : "") + SettingsController.rxGainDb + " dB"
                onCommitted: (v) => SettingsController.rxGainDb = v
            }
            LevelMeter {
                x: 24; width: parent.width - 48
                level: RxController.level; zoneStart: RxController.zoneStart; zoneEnd: RxController.zoneEnd
                word: RxController.levelWord; active: RxController.listening
            }
            PrefGroup { text: qsTr("Sound out") }
            PreferenceRow {
                icon: Icons.volume; title: qsTr("Speaker"); chevron: true
                summary: SettingsController.outputDevice === "default" ? qsTr("System default") : SettingsController.outputDevice
                onClicked: speakerDialog.open = true
            }
            // the slider changes the device Android plays music on: when the speaker above is another one, the note says so instead
            Item {
                visible: AppModel.volumeMismatch
                width: parent.width; height: mismatchNote.height + 8
                VolumeNote { id: mismatchNote; objectName: "settingsVolumeNote"; x: 24; width: parent.width - 48 }
            }
            SliderRow {
                visible: AppModel.mediaVolumeAvailable && !AppModel.volumeMismatch
                title: qsTr("Media volume"); summary: qsTr("Sets how loud a picture is sent")
                from: 0; to: 100; stepSize: 1; value: AppModel.mediaVolume
                valueText: AppModel.mediaVolume + " %"
                onCommitted: (v) => AppModel.mediaVolume = v
            }
            Item {
                id: testSoundRow
                objectName: "testSoundRow"
                width: parent.width; height: 64
                // the sending screen is behind Settings (#240): the progress and Stop are here while the test picture goes out
                readonly property bool running: TxController.sampleActive || TxController.sending
                readonly property int percent: Math.round(TxController.progress * 100)
                ThemedButton {
                    id: testSoundButton
                    x: 24; anchors.verticalCenter: parent.verticalCenter
                    text: testSoundRow.running ? qsTr("Stop") : qsTr("Test sound"); highlighted: !testSoundRow.running
                    onClicked: testSoundRow.running ? TxController.stop() : TxController.sendSampleImage()
                    Accessible.name: testSoundRow.running ? qsTr("Stop the test picture") : qsTr("Send a short test picture")
                }
                Column {
                    visible: testSoundRow.running
                    anchors.left: testSoundButton.right; anchors.leftMargin: 16
                    anchors.right: parent.right; anchors.rightMargin: 24
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Text {
                        objectName: "testSoundPercent"
                        width: parent.width
                        text: testSoundRow.percent + " %" + (TxController.remainingText !== "" ? "  ·  " + qsTr("%1 left").arg(TxController.remainingText) : "")
                        color: Theme.surfaceOn; font.pixelSize: Theme.sp(14); elide: Text.ElideRight
                        Accessible.role: Accessible.ProgressBar
                        Accessible.name: qsTr("Test picture, %1 percent sent").arg(testSoundRow.percent)
                    }
                    ProgressLine { width: parent.width; value: TxController.progress }
                }
            }
            Text {
                objectName: "testSoundError"
                visible: TxController.sampleError !== "" && !testSoundRow.running
                width: parent.width; leftPadding: 24; rightPadding: 24; bottomPadding: 8
                text: TxController.sampleError
                color: Theme.error; font.pixelSize: Theme.sp(13); wrapMode: Text.WordWrap
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            Text {
                visible: !testSoundRow.running
                width: parent.width; leftPadding: 24; rightPadding: 24; bottomPadding: 8
                text: qsTr("Sends a short picture, about 12 seconds. With a radio connected it goes on the air.")
                color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(13); wrapMode: Text.WordWrap
            }
            Text {
                visible: SettingsController.routeDetail !== ""
                width: parent.width; leftPadding: 24; rightPadding: 24; bottomPadding: 8
                text: qsTr("In use: %1").arg(SettingsController.routeDetail)
                color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(13); wrapMode: Text.WordWrap
            }
            PrefGroup { text: qsTr("Sound channels") }
            PreferenceRow {
                objectName: "duplicateChannelRow"
                icon: Icons.volume; title: qsTr("The same sound in both channels"); summary: qsTr("For an interface or a radio that listens to one channel only")
                checkable: true; checked: SettingsController.duplicateChannel
                onToggled: (on) => SettingsController.duplicateChannel = on
            }
            PreferenceRow {
                objectName: "swapChannelRow"
                icon: Icons.volume; title: qsTr("Swap left and right"); summary: qsTr("The microphone and the speaker use the other channel")
                checkable: true; checked: SettingsController.swapChannel; enabledRow: !SettingsController.duplicateChannel
                onToggled: (on) => SettingsController.swapChannel = on
            }
            PreferenceRow {
                objectName: "pttToneRow"
                icon: Icons.volume; title: qsTr("Key tone in the other channel"); summary: qsTr("The picture in one channel, a tone for the radio's key in the other")
                checkable: true; checked: SettingsController.pttToneOtherChannel; enabledRow: !SettingsController.duplicateChannel
                onToggled: (on) => SettingsController.pttToneOtherChannel = on
            }
            PreferenceRow {
                objectName: "cm108CardRow"
                icon: Icons.volume; title: qsTr("Set the CM108's volumes"); summary: qsTr("Full output, no automatic gain on the input. The sound restarts for a moment when it starts")
                checkable: true; checked: SettingsController.cm108CardControls
                onToggled: (on) => SettingsController.cm108CardControls = on
            }
            PrefGroup { text: qsTr("Radio control") }
            PreferenceRow {
                icon: Icons.usb; title: qsTr("USB interface"); chevron: true
                summary: SettingsController.adapters.length === 0 ? qsTr("None found. Plug in the adapter.") : (SettingsController.adapterText !== "" ? SettingsController.adapterText : qsTr("Not chosen"))
                enabledRow: SettingsController.adapters.length > 0
                onClicked: adapterDialog.open = true
            }
            PreferenceRow {
                icon: Icons.settings; title: qsTr("Radio"); chevron: true
                summary: SettingsController.radioModelText !== "" ? SettingsController.radioModelText : qsTr("No radio control")
                onClicked: screen.page = 6
            }
            PreferenceRow {
                icon: Icons.send; title: qsTr("Push to talk"); chevron: true
                summary: SettingsController.pttMode === 1 ? qsTr("RTS line") : SettingsController.pttMode === 2 ? qsTr("DTR line")
                       : SettingsController.pttMode === 3 ? qsTr("CAT command")
                       : SettingsController.pttMode === 4 ? qsTr("CM108 USB interface") : qsTr("None (VOX or by hand)")
                onClicked: pttDialog.open = true
            }
            PreferenceRow {
                visible: SettingsController.pttMode === 4
                icon: Icons.tune; title: qsTr("CM108 pin"); chevron: true
                summary: qsTr("GPIO %1").arg(SettingsController.cm108Gpio)
                onClicked: cm108PinDialog.open = true
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Speed"); chevron: true
                summary: SettingsController.radioModel === "" ? qsTr("Choose a radio first") : qsTr("%1 baud").arg(SettingsController.baudRate)
                enabledRow: SettingsController.radioModel !== ""
                onClicked: baudDialog.open = true
            }
            PreferenceRow {
                objectName: "radioDetailsRow"
                icon: Icons.tune; title: qsTr("Radio details"); chevron: true
                summary: qsTr("Delay, CI-V address, serial format, key line")
                onClicked: screen.page = 17
            }
            Item {
                width: parent.width; height: 64
                ThemedButton {
                    x: 24; anchors.verticalCenter: parent.verticalCenter
                    text: SettingsController.pttTesting ? qsTr("Keying...") : qsTr("Test push to talk")
                    enabled: SettingsController.pttMode !== 0 && !SettingsController.pttTesting && !TxController.sending
                    onClicked: SettingsController.testPtt()
                    Accessible.name: qsTr("Key the transmitter for a moment")
                }
            }
            Text {
                width: parent.width; leftPadding: 24; rightPadding: 24; bottomPadding: 12
                text: qsTr("Keys the transmitter for a second. Turn the radio's power down or disconnect the antenna first.")
                color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(13); wrapMode: Text.WordWrap
            }
        }

        // ---- the radio list: hundreds of models, so a search first ----
        Item {
            id: radioPage
            property string filter: ""
            readonly property var models: {
                const all = SettingsController.radioModels
                const f = filter.trim().toLowerCase()
                return f === "" ? all : all.filter(m => m.toLowerCase().indexOf(f) >= 0)
            }
            Item {
                id: radioBar
                y: screen.topInset; width: parent.width; height: Theme.appBarHeight
                Item {
                    x: 4; width: Theme.tap; height: parent.height
                    Icon { anchors.centerIn: parent; path: Icons.back; color: Theme.surfaceOn }
                    TapHandler { margin: Theme.tapMargin(parent); onTapped: screen.page = 5 }
                    Accessible.onPressAction: { screen.page = 5 }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Back")
                }
                Text { x: 64; height: parent.height; verticalAlignment: Text.AlignVCenter; text: qsTr("Radio"); color: Theme.surfaceOn; font.pixelSize: Theme.sp(22); Accessible.role: Accessible.Heading }
            }
            Field {
                id: search
                anchors.top: radioBar.bottom; anchors.topMargin: 4
                x: 16; width: parent.width - 32
                placeholderText: qsTr("Search: Kenwood, TS-480, IC-7300 ...")
                font.pixelSize: Theme.sp(16)
                color: Theme.surfaceOn; placeholderTextColor: Theme.outline
                Material.accent: Theme.primary
                inputMethodHints: Qt.ImhNoPredictiveText
                onTextChanged: radioPage.filter = text
                Accessible.name: qsTr("Search the radios")
            }
            ListView {
                anchors.top: search.bottom; anchors.topMargin: 4
                anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width, 640)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollIndicator.vertical: ScrollIndicator {}
                header: PreferenceRow {
                    title: qsTr("No radio control"); summary: qsTr("Use VOX, or the key line of the adapter")
                    onClicked: { SettingsController.radioModel = ""; screen.page = 5 }
                }
                model: radioPage.models
                delegate: PreferenceRow {
                    required property string modelData
                    title: modelData.trim()
                    onClicked: { SettingsController.radioModel = modelData; screen.page = 5 }
                }
                footer: Item { width: 1; height: screen.bottomInset + 24 }
            }
        }

        // ---- receive ----
        SettingsPage {
            title: qsTr("Receive"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 4
            PreferenceRow {
                icon: Icons.mic; title: qsTr("Sensitivity"); chevron: true
                summary: RxController.sensitivity === 0 ? qsTr("Low") : RxController.sensitivity === 2 ? qsTr("High") : RxController.sensitivity === 3 ? qsTr("DX (weak signals)") : qsTr("Normal")
                onClicked: sensitivityDialog.open = true
            }
            SliderRow {
                title: qsTr("Keep a picture when this much came in"); summary: qsTr("A picture that stops early is still kept when it reached this share")
                from: 0; to: 100; stepSize: 5; value: RxController.minCompletion
                valueText: RxController.minCompletion + " %"
                onCommitted: (v) => RxController.minCompletion = v
            }
            PreferenceRow {
                icon: Icons.image; title: qsTr("Save pictures automatically"); summary: qsTr("When one is complete")
                checkable: true; checked: RxController.autoSave
                onToggled: (on) => RxController.autoSave = on
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Correct slant"); summary: qsTr("Straighten pictures from a radio whose clock is off")
                checkable: true; checked: RxController.autoSlant
                onToggled: (on) => RxController.autoSlant = on
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Picture filter"); chevron: true
                summary: RxController.pictureFilter === 1 ? qsTr("Sharp") : RxController.pictureFilter === 2 ? qsTr("Sharpest") : qsTr("Standard")
                onClicked: pictureFilterDialog.open = true
            }
            PreferenceRow {
                icon: Icons.autoFix; title: qsTr("Denoise (experimental)"); summary: qsTr("Shows a noise-reduced picture when reception ends and saves a copy; the original is kept")
                checkable: true; checked: RxController.cleanCopy
                onToggled: (on) => RxController.cleanCopy = on
            }
        }

        // ---- identification ----
        SettingsPage {
            title: qsTr("CW and waterfall"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 4
            PrefGroup { text: qsTr("CW") }
            TextRow { label: qsTr("Text sent as CW"); hint: qsTr("Text sent as CW"); text: SettingsController.cwText; onCommitted: (t) => SettingsController.cwText = t }
            SliderRow {
                title: qsTr("Tone"); from: 300; to: 1500; stepSize: 10; value: SettingsController.cwTone
                valueText: SettingsController.cwTone + " Hz"
                onCommitted: (v) => SettingsController.cwTone = v
            }
            SliderRow {
                title: qsTr("Speed"); from: 5; to: 40; stepSize: 1; value: SettingsController.cwSpeed
                valueText: SettingsController.cwSpeed + " WPM"
                onCommitted: (v) => SettingsController.cwSpeed = v
            }
            PrefGroup { text: qsTr("Waterfall text") }
            SliderRow {
                title: qsTr("Letter size"); from: 8; to: 32; stepSize: 1; value: SettingsController.wfFontSize
                valueText: SettingsController.wfFontSize + " pt"
                onCommitted: (v) => SettingsController.wfFontSize = v
            }
            PreferenceRow {
                icon: Icons.bold; title: qsTr("Bold letters"); checkable: true; checked: SettingsController.wfBold
                onToggled: (on) => SettingsController.wfBold = on
            }
            PreferenceRow {
                objectName: "wfFontRow"
                icon: Icons.textItem; title: qsTr("Font"); summary: SettingsController.wfFont; chevron: true
                onClicked: wfFontSheet.open = true
            }
            TextRow { label: qsTr("Sample text"); hint: qsTr("Sample text"); text: SettingsController.wfSample; onCommitted: (t) => SettingsController.wfSample = t }
            PrefGroup { text: qsTr("Markers in the waterfall") }
            Repeater {
                model: [
                    {key: "startPic", label: qsTr("Before a picture")}, {key: "endPic", label: qsTr("After a picture")},
                    {key: "fix", label: qsTr("Repair request: fix")}, {key: "bsr", label: qsTr("Repair request: BSR")},
                    {key: "startBin", label: qsTr("Before a file")}, {key: "endBin", label: qsTr("After a file")},
                    {key: "startRepeater", label: qsTr("Before a repeater message")}, {key: "endRepeater", label: qsTr("After a repeater message")}]
                delegate: TextRow {
                    required property var modelData
                    label: modelData.label; hint: modelData.label
                    text: { const f = SettingsController.wfFontSize; return f >= 0 ? SettingsController.waterfallText(modelData.key) : "" }
                    onCommitted: (t) => SettingsController.setWaterfallText(modelData.key, t)
                }
            }
        }

        // ---- calibration of the sound clock ----
        CalibrationOverviewPage {
            id: calOverview
            objectName: "calibrationOverview"
            topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 4
            onChoose: (m) => { Calibration.open(m); screen.page = 9 + m }
        }
        CalibrationNtpPage {
            topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 9
            onSaved: screen.page = 9
        }
        CalibrationWwvPage {
            topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 9
            onSaved: screen.page = 9
        }
        CalibrationSstvPage {
            id: calSstv
            topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 9
        }

        // ---- the DRM profiles and the frequencies ----
        DrmProfilesPage {
            topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 4
            onChoose: (i) => { drmEdit.profileIndex = i; screen.page = 14 }
        }
        DrmProfilePage {
            id: drmEdit
            objectName: "drmProfilePage"
            topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 13
        }
        FrequenciesPage {
            id: freqPage
            objectName: "frequenciesPage"
            topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 4
            onOpenRadio: screen.page = 5
        }

        // ---- appearance ----
        SettingsPage {
            title: qsTr("Appearance"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 0
            Text {
                width: parent.width; leftPadding: 24; rightPadding: 24; topPadding: 8; bottomPadding: 8
                text: qsTr("The colors of the program. The text keeps the size of the phone's own setting.")
                color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(14); wrapMode: Text.WordWrap
            }
            Repeater {
                model: [
                    {text: qsTr("Follow the phone"), hint: qsTr("Light by day, dark by night, as the phone is set")},
                    {text: qsTr("Light"), hint: qsTr("Always light")},
                    {text: qsTr("Dark"), hint: qsTr("Always dark: near black, bright text")},
                    {text: qsTr("Dim"), hint: qsTr("Dark with less light, for a dark room")},
                    {text: qsTr("Night"), hint: qsTr("Red on black, easy on the night vision")}
                ]
                delegate: RadioRow {
                    required property var modelData
                    required property int index
                    title: modelData.text; summary: modelData.hint
                    checked: AppModel.theme === index
                    onClicked: AppModel.theme = index
                }
            }
            Item { width: 1; height: 8 }
            PreferenceRow {
                title: qsTr("Tint the pictures in Night")
                summary: AppModel.theme !== 4 ? qsTr("Choose Night above to use this") : AppModel.tintPictures ? qsTr("The pictures and the waterfall are red")
                         : qsTr("The pictures keep their colors; the waterfall is red")
                checkable: true; checked: AppModel.tintPictures; enabledRow: AppModel.theme === 4
                onToggled: (on) => AppModel.tintPictures = on
            }
        }

        // ---- radio details: what a radio on a USB adapter may need; the usual values are set ----
        SettingsPage {
            title: qsTr("Radio details"); topInset: screen.topInset; bottomInset: screen.bottomInset
            onBack: screen.page = 5
            Text {
                width: parent.width; leftPadding: 24; rightPadding: 24; topPadding: 8; bottomPadding: 8
                text: qsTr("Only for a radio that needs them. The usual values are already set.")
                color: Theme.surfaceVariantOn; font.pixelSize: Theme.sp(14); wrapMode: Text.WordWrap
            }
            PrefGroup { text: qsTr("Push to talk") }
            SliderRow {
                objectName: "txDelayRow"
                title: qsTr("Delay after keying"); summary: qsTr("How long the radio gets to switch to send before the picture starts")
                from: 0; to: 2000; stepSize: 50; value: Math.round(SettingsController.txOnDelay * 1000)
                valueText: Math.round(SettingsController.txOnDelay * 1000) + " ms"
                onCommitted: (v) => SettingsController.txOnDelay = v / 1000
            }
            PreferenceRow {
                objectName: "polarityRow"
                icon: Icons.tune; title: qsTr("Key line"); chevron: true
                summary: !SettingsController.pttInvertible ? qsTr("Only for the RTS or DTR line with no radio chosen")
                         : SettingsController.pttInverted ? qsTr("Low when sending") : qsTr("High when sending")
                enabledRow: SettingsController.pttInvertible
                onClicked: polarityDialog.open = true
            }
            PrefGroup { text: qsTr("Radio control (CAT)") }
            TextRow {
                objectName: "civRow"
                label: qsTr("CI-V address"); hint: qsTr("CI-V address of an Icom radio, for example 94")
                text: SettingsController.civAddress; enabled: SettingsController.radioModel !== ""; opacity: enabled ? 1 : 0.5
                onCommitted: (t) => SettingsController.civAddress = t
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Parity"); chevron: true; enabledRow: SettingsController.radioModel !== ""
                summary: [qsTr("None"), qsTr("Odd"), qsTr("Even")][SettingsController.parity]
                onClicked: parityDialog.open = true
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Stop bits"); chevron: true; enabledRow: SettingsController.radioModel !== ""
                summary: SettingsController.stopBits
                onClicked: stopBitsDialog.open = true
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Data bits"); chevron: true; enabledRow: SettingsController.radioModel !== ""
                summary: SettingsController.dataBits
                onClicked: dataBitsDialog.open = true
            }
            PreferenceRow {
                icon: Icons.tune; title: qsTr("Handshake"); chevron: true; enabledRow: SettingsController.radioModel !== ""
                summary: [qsTr("Default"), qsTr("None"), qsTr("Hardware"), qsTr("XOn/XOff")][SettingsController.handshake]
                onClicked: handshakeDialog.open = true
            }
        }
    }

    FontSheet {
        id: wfFontSheet
        objectName: "wfFontSheet"
        current: SettingsController.wfFont
        onPicked: (family) => { SettingsController.wfFont = family; wfFontSheet.open = false }
    }
    ChoiceDialog {
        id: polarityDialog
        title: qsTr("Key line")
        options: [{text: qsTr("High when sending"), hint: qsTr("The usual one")}, {text: qsTr("Low when sending"), hint: qsTr("For an interface that turns the line over")}]
        current: SettingsController.pttInverted ? 1 : 0
        onPicked: (i) => SettingsController.pttInverted = (i === 1)
    }
    ChoiceDialog {
        id: parityDialog
        title: qsTr("Parity")
        options: [qsTr("None"), qsTr("Odd"), qsTr("Even")]
        current: SettingsController.parity
        onPicked: (i) => SettingsController.parity = i
    }
    ChoiceDialog {
        id: stopBitsDialog
        title: qsTr("Stop bits")
        options: ["1", "2"]
        current: SettingsController.stopBits - 1
        onPicked: (i) => SettingsController.stopBits = i + 1
    }
    ChoiceDialog {
        id: dataBitsDialog
        title: qsTr("Data bits")
        options: ["7", "8"]
        current: SettingsController.dataBits - 7
        onPicked: (i) => SettingsController.dataBits = i + 7
    }
    ChoiceDialog {
        id: handshakeDialog
        title: qsTr("Handshake")
        options: [qsTr("Default"), qsTr("None"), qsTr("Hardware"), qsTr("XOn/XOff")]
        current: SettingsController.handshake
        onPicked: (i) => SettingsController.handshake = i
    }

    ChoiceDialog {
        id: formatDialog
        title: qsTr("Picture file format")
        options: SettingsController.imageFormats.map(f => ({text: f.toUpperCase(), hint: f === "png" ? qsTr("No loss, larger files") : f === "jpg" || f === "jpeg" ? qsTr("Smaller files") : f === "avif" ? qsTr("Smallest files") : ""}))
        current: SettingsController.imageFormats.indexOf(SettingsController.imageFormat)
        onPicked: (i) => SettingsController.imageFormat = SettingsController.imageFormats[i]
    }
    ChoiceDialog {
        id: micDialog
        title: qsTr("Microphone")
        options: SettingsController.inputDevices.map(d => ({text: d === "default" ? qsTr("System default") : d}))
        current: SettingsController.inputDevices.indexOf(SettingsController.inputDevice)
        onPicked: (i) => SettingsController.inputDevice = SettingsController.inputDevices[i]
    }
    ChoiceDialog {
        id: speakerDialog
        objectName: "speakerDialog"
        title: qsTr("Speaker")
        options: SettingsController.outputDevices.map(d => ({text: d === "default" ? qsTr("System default") : d}))
        current: SettingsController.outputDevices.indexOf(SettingsController.outputDevice)
        onPicked: (i) => SettingsController.outputDevice = SettingsController.outputDevices[i]
    }
    ChoiceDialog {
        id: presetDialog
        title: qsTr("Microphone processing")
        options: [
            {text: qsTr("Automatic"), hint: qsTr("Unprocessed if the phone has it")},
            {text: qsTr("Unprocessed"), hint: qsTr("Best for pictures")},
            {text: qsTr("Voice recognition"), hint: qsTr("Some noise reduction")},
            {text: qsTr("Standard"), hint: qsTr("The phone may level and filter the sound")}]
        current: SettingsController.micPreset
        onPicked: (i) => SettingsController.micPreset = i
    }
    ChoiceDialog {
        id: adapterDialog
        title: qsTr("USB interface")
        options: SettingsController.adapters.map(a => ({text: a.text}))
        current: { const a = SettingsController.adapters; for (let i = 0; i < a.length; i++) if (a[i].name === SettingsController.adapter) return i; return -1 }
        onPicked: (i) => SettingsController.adapter = SettingsController.adapters[i].name
    }
    ChoiceDialog {
        id: pttDialog
        title: qsTr("Push to talk")
        options: [
            {text: qsTr("None"), hint: qsTr("The radio uses VOX, or you key it by hand")},
            {text: qsTr("RTS line"), hint: qsTr("Digirig and most radio cables")},
            {text: qsTr("DTR line"), hint: qsTr("Some cables use this one instead")},
            {text: qsTr("CAT command"), hint: qsTr("The radio keys itself on a command")},
            {text: qsTr("CM108 USB interface"), hint: qsTr("A USB sound card that keys the radio with a pin")}]
        current: SettingsController.pttMode
        onPicked: (i) => SettingsController.pttMode = i
    }
    ChoiceDialog {
        id: cm108PinDialog
        title: qsTr("CM108 pin")
        options: [1, 2, 3, 4].map(n => ({text: qsTr("GPIO %1").arg(n), hint: n === 3 ? qsTr("The usual one") : ""}))
        current: SettingsController.cm108Gpio - 1
        onPicked: (i) => SettingsController.cm108Gpio = i + 1
    }
    ChoiceDialog {
        id: baudDialog
        readonly property var rates: [1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200]
        title: qsTr("Speed")
        options: rates.map(r => ({text: qsTr("%1 baud").arg(r)}))
        current: rates.indexOf(SettingsController.baudRate)
        onPicked: (i) => SettingsController.baudRate = rates[i]
    }
    ChoiceDialog {
        id: sensitivityDialog
        title: qsTr("Sensitivity")
        options: [
            {text: qsTr("Low"), hint: qsTr("Fewer false starts, needs a clean signal")},
            {text: qsTr("Normal"), hint: qsTr("The usual choice")},
            {text: qsTr("High"), hint: qsTr("Starts on weaker signals")},
            {text: qsTr("DX (weak signals)"), hint: qsTr("Weakest signals, more false starts")}]
        current: RxController.sensitivity
        onPicked: (i) => RxController.sensitivity = i
    }
    ChoiceDialog {
        id: pictureFilterDialog
        title: qsTr("Picture filter")
        options: [
            {text: qsTr("Standard"), hint: qsTr("Cleanest on weak signals")},
            {text: qsTr("Sharp"), hint: qsTr("Sharper edges, a little more noise")},
            {text: qsTr("Sharpest"), hint: qsTr("As sharp as MMSSTV, for clean signals")}]
        current: RxController.pictureFilter
        onPicked: (i) => RxController.pictureFilter = i
    }
    ChoiceDialog {
        id: miceBaudDialog
        title: qsTr("Speed")
        options: [{text: qsTr("1200 baud"), hint: qsTr("VHF and UHF FM, tones of 1200 and 2200 Hz")},
                  {text: qsTr("300 baud"), hint: qsTr("HF single sideband, tones of 1600 and 1800 Hz")}]
        current: SettingsController.miceBaud
        onPicked: (i) => SettingsController.miceBaud = i
    }
    ChoiceDialog {
        id: miceMessageDialog
        title: qsTr("Message")
        options: SettingsController.miceMessages.map(function(t) {return {text: t}})
        current: SettingsController.miceMessage
        onPicked: (i) => SettingsController.miceMessage = i
    }
    ChoiceDialog {
        id: miceSymbolDialog
        title: qsTr("Symbol")
        options: SettingsController.miceSymbols.map(function(t) {return {text: t}})
        current: SettingsController.miceSymbol
        onPicked: (i) => SettingsController.miceSymbol = i
    }
    ChoiceDialog {
        id: coordDialog
        title: qsTr("Coordinate format")
        options: [{text: qsTr("Decimal degrees"), hint: "47.60620 -122.33210"}, {text: qsTr("Degrees and minutes (APRS)"), hint: "4736.37N 12219.93W"}]
        current: SettingsController.coordFormat
        onPicked: (i) => SettingsController.coordFormat = i
    }
}
