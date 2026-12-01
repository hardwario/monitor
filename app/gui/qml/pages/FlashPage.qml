// The Flash page of a device tab (plan/features/0006-m3-flash-settings.md; ADR-0049, ADR-0055):
// header with "Guide me" (flash wizard, shown only when it is registered, 0010), then 1 kind cards,
// 2 firmware file, 3 options (application firmware; plan 0033: for LTE firmware a text and
// [Update LTE firmware…] instead; plan 0040: the LoRaWAN module card's Flash opens the LoRaWAN module
// wizard), the maintenance section and the sticky Flash bar. While an operation
// runs the cards are replaced by the progress card; afterwards the result card is shown. Files can
// be dropped anywhere on the page. Gets `tab` and `vm` from the PageHost (page contract, 0004).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: page

    property DeviceTabViewModel tab
    property FlashViewModel vm
    // The last view model: the PageHost resets `vm` to null while a closed tab's page is torn down
    // (its view model lives until after the page); the content keeps using it until then.
    property FlashViewModel model: null
    readonly property bool running: page.model !== null && (page.model.opState === FlashViewModel.Running
                                                            || page.model.opState === FlashViewModel.Cancelling)
    readonly property bool showResult: page.model !== null && (page.model.opState === FlashViewModel.Succeeded
                                                               || page.model.opState === FlashViewModel.Failed
                                                               || page.model.opState === FlashViewModel.Cancelled)

    Binding on model {
        value: page.vm
        when: page.vm !== null
        restoreMode: Binding.RestoreNone
    }

    objectName: "flashPage"

    function browse() {
        // Plan 0051 (ADR-0381): application firmware starts in the backups folder when copies exist.
        if (page.model && page.model.source.backupsFolder.toString() !== "")
            fileDialog.currentFolder = page.model.source.backupsFolder;
        fileDialog.open();
    }

    Connections {
        target: page.model

        function onChooseFileRequested() {
            page.browse();
        }

        function onSettingsRequested(sectionId: string) {
            AppViewModel.openSettings(sectionId);
        }

        function onConfirmationRequested() {
            confirmDialog.open();
        }

        function onAnnouncement(text: string) {
            page.Accessible.announce(text);
        }
    }

    // The content exists only while the page has its view model (set by the PageHost after the
    // page was created).
    // Plan 0044: a remote tab offers the remote operations only (catalog firmware, erase,
    // recover, reset through the customer's Monitor).
    ScrollView {
        objectName: "remoteFlashContent"
        anchors.fill: parent
        visible: page.tab !== null && page.tab.transport === "remote"
        contentWidth: availableWidth

        RemoteFlashCard {
            x: Theme.spacingXl
            y: Theme.spacingXl
            width: Math.min(820, parent.width - 2 * Theme.spacingXl)
            join: page.tab ? page.tab.remoteJoin : null
        }
    }

    Loader {
        objectName: "flashContent"
        anchors.fill: parent
        active: page.model !== null && !(page.tab !== null && page.tab.transport === "remote")
        sourceComponent: Component {
            ColumnLayout {
                spacing: 0

                ScrollView {
                    id: scroll

                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth

                    ColumnLayout {
                        id: formColumn

                        objectName: "flashForm"
                        x: Math.max(Theme.spacingXl, (scroll.availableWidth - width) / 2)
                        width: Math.min(880, scroll.availableWidth - 2 * Theme.spacingXl)
                        spacing: Theme.spacingM

                        Item {
                            implicitHeight: Theme.spacingS
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.spacingM

                            Label {
                                textFormat: Text.PlainText
                                objectName: "flashTitle"
                                Layout.fillWidth: true
                                text: AppViewModel.pages.revision >= 0 ? AppViewModel.pages.title("flash") : ""
                                font: Theme.fontTitle
                                color: Theme.text
                                Accessible.role: Accessible.Heading
                            }

                            // Amended by 0010: the flash wizard; hidden until it is registered and
                            // (0035, ADR-0245) shown only while Application firmware is selected.
                            HButton {
                                objectName: "guideMe"
                                kind: "ghost"
                                visible: AppViewModel.launcher.canOpen("flash-firmware") && page.model !== null
                                         && page.model.kind === FirmwareSourceViewModel.AppFirmware
                                text: qsTr("Guide me")
                                onClicked: page.tab.openWizard("flash-firmware")
                            }
                        }

                        ProgressCard {
                            objectName: "progressCard"
                            Layout.fillWidth: true
                            visible: page.running
                            vm: page.model
                        }

                        ResultCard {
                            Layout.fillWidth: true
                            visible: page.showResult
                            vm: page.model
                        }

                        ColumnLayout {
                            objectName: "flashForm"
                            Layout.fillWidth: true
                            visible: !page.running && !page.showResult
                            spacing: Theme.spacingM

                            KindCards {
                                Layout.fillWidth: true
                                vm: page.model
                            }

                            SourceCard {
                                Layout.fillWidth: true
                                visible: page.model.kind === FirmwareSourceViewModel.AppFirmware
                                         || page.model.kind === FirmwareSourceViewModel.Stm32Firmware
                                         || page.model.kind === FirmwareSourceViewModel.LrwFirmware
                                source: page.model.source
                                // Plan 0040: the cabling note of the LoRaWAN module (always shown);
                                // plan 0058: the identity sentence of a STICKER and its docs link.
                                cableNote: page.model.kind === FirmwareSourceViewModel.LrwFirmware ? page.model.lrwCableText
                                                                                                    : page.model.identityNote
                                guideLinkText: page.model.updateGuideText
                                guideLinkUrl: page.model.updateGuideUrl
                                onBrowseRequested: page.browse()
                            }

                            OptionsCard {
                                Layout.fillWidth: true
                                visible: (page.model.kind === FirmwareSourceViewModel.AppFirmware
                                          && (page.model.haltAvailable || page.model.source.hasUicr))
                                         || page.model.kind === FirmwareSourceViewModel.Stm32Firmware
                                         || page.model.kind === FirmwareSourceViewModel.LrwFirmware
                                vm: page.model
                            }

                            // Plan 0033 (ADR-0234): the LTE MCU is updated by the guided procedure.
                            FlashCard {
                                objectName: "lteUpdateCard"
                                Layout.fillWidth: true
                                visible: page.model.kind === FirmwareSourceViewModel.LteFirmware
                                number: 2
                                title: qsTr("LTE firmware update")

                                Label {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: qsTr("Updating the LTE MCU needs the J-Link moved between the APP and LTE connectors. The guide stops the application, updates the LTE MCU and puts the application back.")
                                    color: Theme.text
                                    wrapMode: Text.Wrap
                                }

                                HButton {
                                    objectName: "lteUpdateButton"
                                    kind: "primary"
                                    text: qsTr("Update LTE firmware…")
                                    enabled: page.model.canRunMaintenance
                                    onClicked: page.model.requestLteUpdate()
                                }
                            }

                            MaintenanceSection {
                                objectName: "maintenance"
                                Layout.fillWidth: true
                                vm: page.model
                                onConfirmRequested: recover => page.model.requestConfirmation(recover)
                            }
                        }

                        Item {
                            implicitHeight: Theme.spacingL
                        }
                    }
                }

                FlashBar {
                    objectName: "flashBar"
                    Layout.fillWidth: true
                    visible: !page.running && !page.showResult
                    vm: page.model
                    // ADR-0204 (D22): the same column as the form (also with a scroll bar).
                    columnX: scroll.leftPadding + formColumn.x
                    columnWidth: formColumn.width
                }
            }
        }
    }

    // Only on the form: a drop on the progress or result card would replace the source behind it.
    DropArea {
        objectName: "flashDropArea"
        anchors.fill: parent
        enabled: !page.running && !page.showResult && page.model !== null
                 && (page.model.kind === FirmwareSourceViewModel.AppFirmware
                     || page.model.kind === FirmwareSourceViewModel.Stm32Firmware
                     || page.model.kind === FirmwareSourceViewModel.LrwFirmware)
        onDropped: drop => page.model.source.loadFile(drop.urls[0])
    }

    FileDialog {
        id: fileDialog

        title: qsTr("Choose a firmware file")
        fileMode: FileDialog.OpenFile
        nameFilters: page.model ? page.model.source.nameFilters : []
        onAccepted: page.model.source.loadFile(fileDialog.selectedFile)
    }

    ConfirmDialog {
        id: confirmDialog

        objectName: "maintenanceConfirm"
        title: page.model ? page.model.confirmation.title ?? "" : ""
        body: page.model ? page.model.confirmation.body ?? "" : ""
        items: page.model ? page.model.confirmation.items ?? [] : []
        consequence: page.model ? page.model.confirmation.consequence ?? "" : ""
        acceptText: page.model ? page.model.confirmation.acceptText ?? "" : ""
        // Plan 0058 (ADR-0407): typed on a STICKER; the view model checks the word.
        confirmPrompt: page.model ? page.model.confirmation.confirmPrompt ?? "" : ""
        typedAccepted: {
            // Read so that the binding is evaluated again for every new confirmation.
            const pending = page.model ? page.model.confirmation : null;
            return pending !== null && page.model.confirmationAccepts(confirmDialog.typedText);
        }
        onAccepted: page.model.confirm(confirmDialog.typedText)
    }

    Shortcut {
        sequence: AppViewModel.shortcuts.portableText("flash.start")
        enabled: page.visible && page.model !== null && page.model.canFlash && !page.running && !page.showResult
        onActivated: page.model.flash()
    }

    Shortcut {
        sequence: AppViewModel.shortcuts.portableText("flash.browse")
        enabled: page.visible && page.model !== null && !page.running && !page.showResult
        onActivated: page.browse()
    }
}
