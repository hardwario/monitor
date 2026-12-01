// "1-Wire slots", a tool of the STICKER Tools page (plan/features/0043-sticker-nfc-gui-tools.md
// step 6): the four slot ROMs (Read), the devices on the bus (Scan), assign / clear / swap, and
// "Save to device" (one set_param with save; the STICKER restarts). Unsaved changes: Back, Read
// and closing the tab ask (ConfirmDialog Discard / Stay). Everything comes from
// StickerW1SlotsViewModel.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: tool

    property StickerW1SlotsViewModel w1: null
    property string pendingAction: ""
    property errorInfo noError
    // Tests.
    readonly property alias discardDialog: discardDialog

    signal leave // Back after the guard

    objectName: "w1Tool"

    // Back from the Tools page: asks when there are changes.
    function requestBack() {
        if (tool.w1 === null || tool.w1.guardLeave("back"))
            tool.leave();
    }

    Connections {
        target: tool.w1

        function onDiscardConfirmationNeeded(action: string, text: string) {
            tool.pendingAction = action;
            discardDialog.body = text;
            discardDialog.open();
        }

        function onBackRequested() {
            tool.leave();
        }
    }

    ScrollView {
        id: scroll

        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            x: Theme.spacingXl
            width: Math.min(900, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingXs
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingM

                HButton {
                    objectName: "w1Read"
                    text: qsTr("Read slots")
                    enabled: tool.w1 !== null && tool.w1.canRead
                    onClicked: tool.w1.read()
                }

                HButton {
                    objectName: "w1Scan"
                    text: qsTr("Scan the bus")
                    enabled: tool.w1 !== null && tool.w1.canRead
                    onClicked: tool.w1.scan()
                }

                BusyIndicator {
                    visible: tool.w1 !== null && tool.w1.busy
                    running: visible && !AppViewModel.reducedMotion
                    implicitWidth: 24
                    implicitHeight: 24
                }

                Label {
                    objectName: "w1Status"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: tool.w1 ? tool.w1.statusText : ""
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }
            }

            ErrorPanel {
                Layout.fillWidth: true
                visible: tool.w1 !== null && tool.w1.error.valid
                error: tool.w1 ? tool.w1.error : tool.noError
                compact: true
                tabIndex: -1
            }

            FlashCard {
                objectName: "w1Slots"
                Layout.fillWidth: true
                title: qsTr("Slots")
                visible: tool.w1 !== null && tool.w1.hasSlots

                Repeater {
                    model: tool.w1 ? tool.w1.slotRows : []

                    delegate: RowLayout {
                        id: slotRow

                        required property var modelData

                        objectName: "w1Slot_" + slotRow.modelData.slot
                        Layout.fillWidth: true
                        spacing: Theme.spacingM

                        Rectangle {
                            Layout.fillHeight: true
                            implicitWidth: 3
                            radius: 1
                            color: slotRow.modelData.changed ? Theme.accent : "transparent"
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.preferredWidth: 70
                            text: qsTr("Slot %1").arg(slotRow.modelData.slot)
                            font: Theme.fontUiStrong
                            color: Theme.text
                        }

                        Label {
                            objectName: "w1SlotRom_" + slotRow.modelData.slot
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: slotRow.modelData.empty ? qsTr("Empty") : slotRow.modelData.rom
                            font: Theme.fontMono
                            color: slotRow.modelData.empty ? Theme.textMuted : Theme.text
                        }

                        HButton {
                            objectName: "w1SlotUp_" + slotRow.modelData.slot
                            kind: "ghost"
                            visible: slotRow.modelData.slot > 1
                            text: qsTr("Swap with %1").arg(slotRow.modelData.slot - 1)
                            onClicked: tool.w1.swap(slotRow.modelData.slot, slotRow.modelData.slot - 1)
                        }

                        HButton {
                            objectName: "w1SlotClear_" + slotRow.modelData.slot
                            kind: "ghost"
                            enabled: !slotRow.modelData.empty
                            text: qsTr("Clear")
                            onClicked: tool.w1.clear(slotRow.modelData.slot)
                        }
                    }
                }
            }

            FlashCard {
                objectName: "w1Scanned"
                Layout.fillWidth: true
                title: qsTr("Devices on the bus")
                visible: tool.w1 !== null && tool.w1.scannedOnce

                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: tool.w1 !== null && tool.w1.scanned.length === 0
                    text: qsTr("No 1-Wire device found.")
                    color: Theme.textMuted
                }

                Repeater {
                    model: tool.w1 ? tool.w1.scanned : []

                    delegate: RowLayout {
                        id: romRow

                        required property var modelData

                        Layout.fillWidth: true
                        spacing: Theme.spacingM

                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: romRow.modelData.slot > 0
                                  ? qsTr("%1 (slot %2)").arg(romRow.modelData.rom).arg(romRow.modelData.slot)
                                  : romRow.modelData.rom
                            font: Theme.fontMono
                            color: Theme.text
                        }

                        Repeater {
                            model: 4

                            delegate: HButton {
                                id: assignButton

                                required property int index

                                objectName: "w1Assign_" + romRow.modelData.rom + "_" + (assignButton.index + 1)
                                kind: "ghost"
                                enabled: tool.w1 !== null && tool.w1.hasSlots
                                text: qsTr("To %1").arg(assignButton.index + 1)
                                Accessible.name: qsTr("Assign to slot %1").arg(assignButton.index + 1)
                                onClicked: tool.w1.assign(assignButton.index + 1, romRow.modelData.rom)
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: tool.w1 !== null && tool.w1.hasSlots
                spacing: Theme.spacingM

                Item {
                    Layout.fillWidth: true
                }

                HButton {
                    objectName: "w1Revert"
                    text: qsTr("Revert")
                    enabled: tool.w1 !== null && tool.w1.hasChanges && !tool.w1.busy
                    onClicked: tool.w1.revert()
                }

                HButton {
                    objectName: "w1Save"
                    kind: "primary"
                    text: qsTr("Save to device")
                    enabled: tool.w1 !== null && tool.w1.canSave
                    Accessible.description: qsTr("Writes the changed slots; the STICKER restarts.")
                    onClicked: tool.w1.save()
                }
            }
        }
    }

    ConfirmDialog {
        id: discardDialog

        objectName: "w1DiscardDialog"
        title: qsTr("Discard the changes?")
        acceptText: qsTr("Discard")
        rejectText: qsTr("Stay")
        destructive: true
        onAccepted: {
            if (tool.w1)
                tool.w1.confirmDiscard(tool.pendingAction);
            tool.pendingAction = "";
        }
        onRejected: tool.pendingAction = ""
    }
}
