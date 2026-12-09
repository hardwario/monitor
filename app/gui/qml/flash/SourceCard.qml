// Flash step 2: the firmware file (drop zone, Browse…), the catalog ID (application firmware only;
// ADR-0054), the recent list filtered to the kind, the summary, the kind hint (ADR-0040) and load
// errors. Binds to a FirmwareSourceViewModel (also used by the flash wizard, 0010).
// Amended by 0021: LTE firmware offers the designated HARDWARIO LTE firmware (default; downloaded
// and verified when its row is shown, ADR-0165) or "Use your own file…"; a valid catalog ID shows
// the firmware's name, version and upload date (ADR-0166); "Find firmware IDs ↗" opens the
// documentation in the UI language (ADR-0167). Plan 0040: the LoRaWAN module card offers its
// designated lora-modem firmware the same way and shows the cabling note (`cableNote`). Plan 0073:
// the chosen firmware is one card (F8, ADR-0493); the backups follow F7 (ADR-0490).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

FlashCard {
    id: card

    required property FirmwareSourceViewModel source
    // A note above the sources (the LoRaWAN module's cabling, plan 0040); "" = none.
    property string cableNote: ""
    property errorInfo noError // default-constructed: invalid (no error)
    readonly property bool designatedShown: card.source !== null
                                            && (card.source.kind === FirmwareSourceViewModel.LteFirmware
                                                || card.source.kind === FirmwareSourceViewModel.LrwFirmware)
                                            && card.source.designatedAvailable
    readonly property bool designatedActive: card.designatedShown
                                             && card.source.lteSource === FirmwareSourceViewModel.Designated
    // The own-file controls (drop zone, catalog ID, recent, summary, hints).
    readonly property bool ownFile: card.source !== null && !card.designatedActive
    readonly property bool busy: card.ownFile
                                 && (card.source.sourceState === FirmwareSourceViewModel.Loading
                                     || card.source.sourceState === FirmwareSourceViewModel.Downloading)
    // The designated download starts when its row is on screen (ADR-0165, automatic).
    readonly property bool wantsDesignated: card.visible && card.designatedActive

    signal browseRequested

    number: 2
    title: qsTr("Firmware")
    onWantsDesignatedChanged: if (card.wantsDesignated) card.source.prepareDesignated()
    Component.onCompleted: if (card.wantsDesignated) card.source.prepareDesignated()

    // Plan 0040: the cabling note of the LoRaWAN module.
    RowLayout {
        objectName: "cableNote"
        Layout.fillWidth: true
        visible: card.cableNote !== ""
        spacing: Theme.spacingS

        Icon {
            Layout.alignment: Qt.AlignTop
            symbol: "info"
            color: Theme.textMuted
            size: 18
        }

        Label {
            objectName: "cableNoteText"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: card.cableNote
            color: Theme.text
            wrapMode: Text.Wrap
        }
    }

    // 0021 (ADR-0165): the designated LTE firmware or an own file.
    ColumnLayout {
        objectName: "lteSources"
        Layout.fillWidth: true
        visible: card.designatedShown
        spacing: Theme.spacingXs

        RadioButton {
            objectName: "designatedRadio"
            Layout.fillWidth: true
            checked: card.designatedActive
            text: card.source ? card.source.designatedTitle : ""
            font: Theme.fontUiStrong
            onClicked: card.source.lteSource = FirmwareSourceViewModel.Designated
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spacingXl
            visible: card.designatedActive
            spacing: Theme.spacingXs

            Label {
                Layout.fillWidth: true
                objectName: "designatedDescription"
                textFormat: Text.PlainText
                text: card.source && card.source.kind === FirmwareSourceViewModel.LrwFirmware
                      ? qsTr("Open LoRaWAN modem firmware by HARDWARIO for the Murata module")
                      : qsTr("LTE application and modem firmware")
                color: Theme.textMuted
                wrapMode: Text.Wrap
            }

            RowLayout {
                objectName: "designatedStatus"
                Layout.fillWidth: true
                visible: card.source ? card.source.designatedState === FirmwareSourceViewModel.DesignatedDownloading
                                       || card.source.designatedState === FirmwareSourceViewModel.DesignatedReady : false
                spacing: Theme.spacingS

                Icon {
                    visible: card.source ? card.source.designatedState === FirmwareSourceViewModel.DesignatedReady : false
                    symbol: "success"
                    color: Theme.success
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "designatedStatusText"
                    text: card.source ? card.source.designatedStatus : ""
                    color: Theme.text
                }

                ProgressBar {
                    objectName: "designatedProgress"
                    Layout.fillWidth: true
                    visible: card.source ? card.source.designatedState === FirmwareSourceViewModel.DesignatedDownloading : false
                    from: 0
                    to: 1
                    value: card.source ? Math.max(0, card.source.designatedProgress) : 0
                    indeterminate: card.source ? card.source.designatedProgress < 0 : false
                }

                Item {
                    Layout.fillWidth: true
                    visible: card.source ? card.source.designatedState === FirmwareSourceViewModel.DesignatedReady : false
                }

                HButton {
                    objectName: "designatedCancel"
                    visible: card.source ? card.source.designatedState === FirmwareSourceViewModel.DesignatedDownloading : false
                    text: qsTr("Cancel")
                    onClicked: card.source.cancelDesignated()
                }
            }

            HButton {
                objectName: "designatedDownload"
                visible: card.source ? card.source.designatedState === FirmwareSourceViewModel.DesignatedIdle : false
                text: qsTr("Download")
                onClicked: card.source.retryDesignated()
            }

            ErrorPanel {
                objectName: "designatedError"
                Layout.fillWidth: true
                visible: card.source ? card.source.designatedError.valid : false
                error: card.source ? card.source.designatedError : card.noError
                primaryAction: ErrorAction.Retry
                keepPrimaryInWizard: true // a working Retry also in the LTE update wizard
                onActionTriggered: card.source.retryDesignated()
            }
        }

        RadioButton {
            objectName: "ownFileRadio"
            Layout.fillWidth: true
            checked: !card.designatedActive
            text: qsTr("Use your own file…")
            onClicked: card.source.lteSource = FirmwareSourceViewModel.OwnFile
        }
    }

    // Drop zone (the whole page accepts drops) and Browse…
    Rectangle {
        Layout.fillWidth: true
        visible: card.ownFile
        implicitHeight: dropRow.implicitHeight + 2 * Theme.spacingM
        radius: Theme.radiusM
        color: Theme.surface
        border.color: Theme.border

        RowLayout {
            id: dropRow

            anchors.fill: parent
            anchors.margins: Theme.spacingM
            spacing: Theme.spacingM

            Icon {
                symbol: "flash"
                color: Theme.textMuted
            }

            Label {
                textFormat: Text.PlainText
                objectName: "dropText"
                Layout.fillWidth: true
                text: card.source ? card.source.dropText : ""
                color: Theme.textMuted
                wrapMode: Text.Wrap
            }

            HButton {
                objectName: "browseButton"
                text: qsTr("Browse…")
                toolTipText: qsTr("Choose a firmware file (%1)").arg(AppViewModel.shortcuts.sequenceText("flash.browse"))
                onClicked: card.browseRequested()
            }
        }
    }

    // Catalog ID (ADR-0054).
    ColumnLayout {
        Layout.fillWidth: true
        visible: card.source ? card.source.catalogAvailable && card.ownFile : false
        spacing: Theme.spacingXs

        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            Label {
                height: Theme.controlHeight
                verticalAlignment: Text.AlignVCenter
                text: qsTr("or firmware ID from the catalog")
                color: Theme.textMuted
            }

            TextField {
                id: idField

                objectName: "catalogIdField"
                width: 320
                height: Theme.controlHeight
                font: Theme.fontMono
                placeholderText: qsTr("e.g. %1").arg("3f2a9c1b…")
                maximumLength: 64
                Accessible.name: qsTr("Firmware ID from the catalog")
                onTextEdited: card.source.checkCatalogId(idField.text)
                onAccepted: card.source.loadCatalogId(idField.text)
            }

            HButton {
                objectName: "downloadButton"
                text: qsTr("Download")
                enabled: idField.text.trim() !== ""
                onClicked: card.source.loadCatalogId(idField.text)
            }

            HButton {
                objectName: "docsLink"
                kind: "ghost"
                text: qsTr("Find firmware IDs ↗")
                toolTipText: card.source ? card.source.docsUrl.toString() : ""
                onClicked: Qt.openUrlExternally(card.source.docsUrl)
            }
        }

        // 0021 (ADR-0166): what the catalog says about the ID; plan 0073 F8 (ADR-0493): only until
        // the ID's download is the chosen firmware (its card below shows the name).
        RowLayout {
            objectName: "catalogInfo"
            Layout.fillWidth: true
            visible: card.source ? card.source.catalogInfoVisible : false
            spacing: Theme.spacingS

            BusyIndicator {
                visible: card.source ? card.source.catalogInfo.lookupState === "loading" : false
                running: visible && !AppViewModel.reducedMotion
                implicitWidth: 16
                implicitHeight: 16
            }

            Icon {
                visible: card.source ? card.source.catalogInfo.lookupState !== "loading" : false
                symbol: card.source && card.source.catalogInfo.lookupState === "found" ? "info" : "warning"
                color: card.source && card.source.catalogInfo.lookupState === "found" ? Theme.textMuted : Theme.warning
                size: 18
            }

            Label {
                textFormat: Text.PlainText
                objectName: "catalogInfoText"
                Layout.fillWidth: true
                text: card.source ? card.source.catalogInfo.text ?? "" : ""
                color: Theme.text
                wrapMode: Text.Wrap
            }
        }

        Label {
            textFormat: Text.PlainText
            objectName: "catalogIdError"
            Layout.fillWidth: true
            visible: card.source ? card.source.catalogIdError !== "" : false
            text: card.source ? card.source.catalogIdError : ""
            font: Theme.fontUiSmall
            color: Theme.error
            wrapMode: Text.Wrap
        }
    }

    // Loading / downloading.
    ColumnLayout {
        Layout.fillWidth: true
        visible: card.busy
        spacing: Theme.spacingXs

        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: card.source ? card.source.sourceSummary : ""
            color: Theme.text
            elide: Text.ElideMiddle
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            ProgressBar {
                objectName: "downloadProgress"
                Layout.fillWidth: true
                from: 0
                to: 1
                value: card.source ? Math.max(0, card.source.downloadProgress) : 0
                indeterminate: card.source ? (card.source.sourceState === FirmwareSourceViewModel.Loading
                                              || card.source.downloadProgress < 0) : false
            }

            HButton {
                visible: card.source ? card.source.sourceState === FirmwareSourceViewModel.Downloading : false
                text: qsTr("Cancel")
                onClicked: card.source.cancelDownload()
            }
        }
    }

    // Plan 0073 F8 (ADR-0493): one card for the chosen firmware - title, status badge, the detail
    // line and (from Advanced) the address range.
    Rectangle {
        objectName: "sourceSummary"
        Layout.fillWidth: true
        visible: card.source ? card.ownFile && card.source.sourceState === FirmwareSourceViewModel.Ready : false
        implicitHeight: summaryColumn.implicitHeight + 2 * Theme.spacingS
        radius: Theme.radiusM
        color: Theme.surface
        border.color: Theme.border

        ColumnLayout {
            id: summaryColumn

            anchors.fill: parent
            anchors.margins: Theme.spacingS
            spacing: Theme.spacingXs

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingS

                Icon {
                    symbol: "success"
                    color: Theme.success
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "summaryTitle"
                    Layout.fillWidth: true
                    text: card.source ? card.source.sourceName : ""
                    font: Theme.fontUiStrong
                    color: Theme.text
                    wrapMode: Text.WrapAnywhere
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "summaryStatus"
                    visible: text !== ""
                    text: card.source ? card.source.sourceStatus : ""
                    font: Theme.fontUiSmall
                    color: Theme.success
                }

                HToolButton {
                    objectName: "clearSource"
                    iconName: "close"
                    text: qsTr("Remove the file")
                    display: AbstractButton.IconOnly
                    onClicked: card.source.clear()
                }
            }

            Label {
                textFormat: Text.PlainText
                objectName: "summaryDetail"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.iconSize + Theme.spacingS
                visible: text !== ""
                text: card.source ? card.source.sourceDetail : ""
                font: Theme.fontUiSmall
                color: Theme.textMuted
                wrapMode: Text.Wrap
            }

            Label {
                textFormat: Text.PlainText
                objectName: "summaryRange"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.iconSize + Theme.spacingS
                visible: text !== ""
                text: card.source ? card.source.addressRange : ""
                font: Theme.fontMonoSmall
                color: Theme.textMuted
                wrapMode: Text.WrapAnywhere
            }
        }
    }

    // Plan 0039 (ADR-0280 D5): the start address of a .bin file (default: the chip's flash start).
    RowLayout {
        objectName: "binAddressRow"
        Layout.fillWidth: true
        visible: card.source ? card.source.binAddressVisible : false
        spacing: Theme.spacingS

        Label {
            text: qsTr("Start address")
            color: Theme.text
        }

        TextField {
            id: binAddressField

            objectName: "binAddressField"
            Layout.preferredWidth: 160
            text: card.source ? card.source.binAddress : ""
            font: Theme.fontMono
            Accessible.name: qsTr("Start address of the .bin file")
            onTextEdited: card.source.binAddress = binAddressField.text
        }

        Label {
            objectName: "binAddressError"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: card.source ? card.source.binAddressError !== "" : false
            text: card.source ? card.source.binAddressError : ""
            font: Theme.fontUiSmall
            color: Theme.error
            wrapMode: Text.Wrap
        }
    }

    // A file of another kind: hint + [Switch] (the kind never changes silently, ADR-0040).
    Rectangle {
        objectName: "kindHint"
        Layout.fillWidth: true
        visible: card.source ? card.source.kindHint !== "" : false
        implicitHeight: hintRow.implicitHeight + 2 * Theme.spacingS
        radius: Theme.radiusS
        color: Theme.warningPanelBg
        Accessible.role: Accessible.AlertMessage
        Accessible.name: card.source ? card.source.kindHint : ""

        RowLayout {
            id: hintRow

            anchors.fill: parent
            anchors.margins: Theme.spacingS
            spacing: Theme.spacingS

            Icon {
                symbol: "info"
                color: Theme.warning
            }

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: card.source ? card.source.sourceName + " — " + card.source.kindHint : ""
                color: Theme.text
                wrapMode: Text.Wrap
            }

            HButton {
                objectName: "switchKind"
                visible: card.source ? card.source.suggestedKind >= 0 : false
                text: qsTr("Switch")
                onClicked: card.source.acceptSuggestedKind()
            }
        }
    }

    // A load or download error (Firmware category: "Choose another file").
    ErrorPanel {
        objectName: "sourceError"
        Layout.fillWidth: true
        visible: card.source ? card.source.error.valid : false
        error: card.source ? card.source.error : card.noError
        keepPrimaryInWizard: true // Choose another file / Dismiss work in a wizard, too
        onActionTriggered: action => action === ErrorAction.ChooseFile ? card.browseRequested()
                                                                        : card.source.clear()
    }

    // Modem update note (modem firmware and LTE bundles).
    RowLayout {
        Layout.fillWidth: true
        visible: card.source ? card.source.modemNoteVisible : false
        spacing: Theme.spacingS

        Icon {
            Layout.alignment: Qt.AlignTop
            symbol: "info"
            color: Theme.textMuted
            size: 18
        }

        Label {
            objectName: "modemNote"
            Layout.fillWidth: true
            text: qsTr("Updating the modem takes 1–3 minutes. The console is disconnected meanwhile.")
            font: Theme.fontUiSmall
            color: Theme.textMuted
            wrapMode: Text.Wrap
        }
    }

    // Plan 0051 (ADR-0381): the application copies of the guided LTE update (newest first), loaded
    // like a file; Open backups folder. Plan 0073 F7 (ADR-0490): hidden in Basic; the button is
    // the newest copy of this device (the menu lists this device's copies and "All backups" for
    // the other devices' copies), or "Backups of other devices" (opens their menu) while the
    // device has none or its serial is unknown. The menus fit their entries (at most 480 px).
    RowLayout {
        id: backupRow

        readonly property var ownBackups: card.source ? card.source.backups.slice(0, card.source.ownBackupCount) : []
        readonly property var otherBackups: card.source ? card.source.backups.slice(card.source.ownBackupCount) : []

        objectName: "backupRow"
        Layout.fillWidth: true
        visible: card.source ? card.ownFile && card.source.backupsVisible : false
        spacing: Theme.spacingS
        onVisibleChanged: if (visible && card.source) card.source.refreshBackups()
        Component.onCompleted: if (card.source) card.source.refreshBackups()

        // The width of a backup menu: its widest entry, between 200 and 480 px.
        function menuWidth(entries) {
            let widest = 0;
            for (let i = 0; i < entries.length; ++i)
                widest = Math.max(widest, backupMetrics.advanceWidth(entries[i].text));
            return Math.min(480, Math.max(200, Math.ceil(widest) + 2 * Theme.spacingL + Theme.spacingS));
        }

        FontMetrics {
            id: backupMetrics

            font: Theme.fontUi
        }

        HButton {
            id: backupLatest

            objectName: "backupLatest"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            kind: "ghost"
            iconName: "history"
            text: card.source ? card.source.backupButtonText : ""
            toolTipText: qsTr("Copies of the application saved before an LTE update erased it. Flash one to go back.")
            onClicked: card.source.ownBackupCount > 0 ? card.source.loadBackup(0)
                                                      : otherMenu.popup(backupLatest, 0, backupLatest.height)
        }

        HToolButton {
            id: backupMenuButton

            objectName: "backupMenuButton"
            visible: card.source ? card.source.ownBackupCount > 0 && card.source.backups.length > 1 : false
            iconName: "expand"
            text: qsTr("All application copies")
            display: AbstractButton.IconOnly
            onClicked: backupMenu.popup(backupMenuButton, 0, backupMenuButton.height)
        }

        // This device's copies, then "All backups".
        Menu {
            id: backupMenu

            objectName: "backupMenu"
            implicitWidth: backupRow.menuWidth(backupRow.ownBackups)

            Instantiator {
                model: backupRow.ownBackups

                delegate: MenuItem {
                    id: ownItem

                    required property int index
                    required property var modelData

                    objectName: "backupItem" + ownItem.index
                    text: ownItem.modelData.text
                    font: Theme.fontUi
                    onTriggered: card.source.loadBackup(ownItem.index)

                    HToolTip {
                        visible: ownItem.hovered && ownItem.implicitWidth > ownItem.width
                        text: ownItem.modelData.text
                        delay: 600
                    }
                }

                onObjectAdded: (index, object) => backupMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => backupMenu.removeItem(object)
            }

            MenuItem {
                objectName: "allBackupsItem"
                visible: backupRow.otherBackups.length > 0
                height: visible ? implicitHeight : 0
                text: qsTr("All backups")
                font: Theme.fontUiStrong
                onTriggered: otherMenu.popup(backupMenuButton, 0, backupMenuButton.height)
            }
        }

        // The other devices' copies (all copies while the serial is unknown).
        Menu {
            id: otherMenu

            objectName: "otherBackupMenu"
            implicitWidth: backupRow.menuWidth(backupRow.otherBackups)

            Instantiator {
                model: backupRow.otherBackups

                delegate: MenuItem {
                    id: otherItem

                    required property int index
                    required property var modelData

                    objectName: "otherBackupItem" + otherItem.index
                    text: otherItem.modelData.text
                    font: Theme.fontUi
                    onTriggered: card.source.loadBackup(card.source.ownBackupCount + otherItem.index)

                    HToolTip {
                        visible: otherItem.hovered && otherItem.implicitWidth > otherItem.width
                        text: otherItem.modelData.text
                        delay: 600
                    }
                }

                onObjectAdded: (index, object) => otherMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => otherMenu.removeItem(object)
            }
        }

        HButton {
            objectName: "openBackupsFolder"
            kind: "ghost"
            text: qsTr("Open backups folder")
            onClicked: card.source.openBackupsFolder()
        }
    }

    // Recent sources of this kind.
    ColumnLayout {
        Layout.fillWidth: true
        visible: card.source ? card.ownFile && card.source.recent.count > 0 : false
        spacing: 0
        // ADR-0385: names of older catalog entries are looked up while the list is shown.
        onVisibleChanged: if (visible && card.source) card.source.resolveRecentNames()
        Component.onCompleted: if (visible && card.source) card.source.resolveRecentNames()

        Label {
            objectName: "recentHeader"
            text: qsTr("Recent")
            font: Theme.fontUiSmall
            color: Theme.textMuted
            Accessible.role: Accessible.Heading
        }

        Repeater {
            model: card.source ? card.source.recent : []

            delegate: ItemDelegate {
                id: recentRow

                required property int index
                required property string name
                required property string detail
                required property string typeText
                required property string dateText

                objectName: "recentRow" + recentRow.index
                Layout.fillWidth: true
                padding: Theme.spacingXs
                Accessible.name: recentRow.name + ", " + recentRow.typeText + ", " + recentRow.dateText
                HToolTip {
                    visible: recentRow.hovered
                    text: recentRow.detail
                    delay: 600
                }
                onClicked: card.source.loadRecent(recentRow.index)

                contentItem: RowLayout {
                    spacing: Theme.spacingM

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: recentRow.name
                        font: Theme.fontMonoSmall
                        color: Theme.text
                        elide: Text.ElideMiddle
                    }

                    Label {
                        textFormat: Text.PlainText
                        text: recentRow.typeText
                        font: Theme.fontUiSmall
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        text: recentRow.dateText
                        font: Theme.fontUiSmall
                        color: Theme.textMuted
                    }

                    HToolButton {
                        iconName: "close"
                        text: qsTr("Remove from the recent list")
                        display: AbstractButton.IconOnly
                        onClicked: card.source.removeRecent(recentRow.index)
                    }
                }
            }
        }
    }
}
