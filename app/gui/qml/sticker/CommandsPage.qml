// The Commands page of a STICKER tab (plan/features/0042-sticker-nfc-gui-core.md, "Commands page"):
// the commands in the groups Tools, Maintenance and Reset; a destructive one asks first with
// ConfirmDialog (the consequence spelled out). While a command runs the progress card shows what
// happens ("Waiting for the STICKER to restart (up to 2 min)…", "Lift the STICKER and place it
// back.") with Cancel; each command shows the result of its last run inline. Everything comes
// from StickerCommandsViewModel; gets `tab` and `vm` from the PageHost (page contract, 0004).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: page

    property DeviceTabViewModel tab
    property StickerCommandsViewModel vm
    // The last view model (the PageHost resets `vm` while a closed tab's page is torn down).
    property StickerCommandsViewModel model: null
    property var pending: null // the command waiting for the confirmation
    // Tests: the confirmation of a destructive command.
    readonly property alias confirmDialog: confirmDialog

    Binding on model {
        value: page.vm
        when: page.vm !== null
        restoreMode: Binding.RestoreNone
    }

    objectName: "stickerCommandsPage"

    function request(command: var) {
        if (command.destructive) {
            page.pending = command;
            confirmDialog.open();
            return;
        }
        page.model.run(command.id);
    }

    ScrollView {
        id: scroll

        anchors.fill: parent
        visible: page.model !== null
        contentWidth: availableWidth

        ColumnLayout {
            x: Theme.spacingXl
            width: Math.min(820, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingS
            }

            WarningBanner {
                objectName: "commandsAbsent"
                Layout.fillWidth: true
                visible: page.tab !== null && page.tab.sticker.state === StickerTabViewModel.Absent
                text: page.tab !== null ? page.tab.sticker.statusText : ""
            }

            // The running command.
            Rectangle {
                objectName: "commandProgress"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.runningId !== ""
                implicitHeight: progressRow.implicitHeight + 2 * Theme.spacingL
                radius: Theme.radiusM
                color: Theme.accentSoft
                border.color: Theme.border

                RowLayout {
                    id: progressRow

                    anchors.fill: parent
                    anchors.margins: Theme.spacingL
                    spacing: Theme.spacingM

                    BusyIndicator {
                        running: parent.visible && !AppViewModel.reducedMotion
                        implicitWidth: 24
                        implicitHeight: 24
                    }

                    Label {
                        id: progressLabel

                        textFormat: Text.PlainText
                        objectName: "commandProgressText"
                        Layout.fillWidth: true
                        text: page.model ? page.model.progressText : ""
                        color: Theme.text
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.StatusBar
                        Accessible.name: progressLabel.text
                        onTextChanged: if (progressLabel.visible) Accessible.announce(progressLabel.text)
                    }

                    HButton {
                        objectName: "commandCancel"
                        enabled: page.model !== null && page.model.canCancel
                        text: qsTr("Cancel")
                        onClicked: page.model.cancel()
                    }
                }
            }

            Repeater {
                model: page.model ? page.model.groups : []

                delegate: FlashCard {
                    id: groupCard

                    required property var modelData

                    objectName: "commandGroup_" + groupCard.modelData.id
                    Layout.fillWidth: true
                    title: groupCard.modelData.title

                    Repeater {
                        model: groupCard.modelData.commands

                        delegate: ColumnLayout {
                            id: commandRow

                            required property var modelData
                            readonly property var result: page.model ? page.model.results[commandRow.modelData.id] : undefined

                            Layout.fillWidth: true
                            spacing: Theme.spacingXs

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.spacingM

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: commandRow.modelData.title
                                        font: Theme.fontUiStrong
                                        color: Theme.text
                                        wrapMode: Text.Wrap
                                    }

                                    Label {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: commandRow.modelData.description
                                        font: Theme.fontUiSmall
                                        color: Theme.textMuted
                                        wrapMode: Text.Wrap
                                    }
                                }

                                HButton {
                                    objectName: "command_" + commandRow.modelData.id
                                    enabled: page.model !== null && page.model.canRun
                                    text: commandRow.modelData.title
                                    Accessible.description: commandRow.modelData.description
                                    onClicked: page.request(commandRow.modelData)
                                }
                            }

                            // The result of the last run.
                            Label {
                                textFormat: Text.PlainText
                                objectName: "commandResult_" + commandRow.modelData.id
                                Layout.fillWidth: true
                                visible: commandRow.result !== undefined
                                text: commandRow.result !== undefined ? commandRow.result.text : ""
                                color: commandRow.result !== undefined && !commandRow.result.ok ? Theme.error : Theme.success
                                wrapMode: Text.Wrap
                            }

                            GridLayout {
                                Layout.fillWidth: true
                                visible: commandRow.result !== undefined && commandRow.result.rows.length > 0
                                columns: 2
                                columnSpacing: Theme.spacingL
                                rowSpacing: 2

                                Repeater {
                                    model: commandRow.result !== undefined ? commandRow.result.rows : []

                                    delegate: RowLayout {
                                        id: resultRow

                                        required property var modelData

                                        Layout.columnSpan: 2
                                        spacing: Theme.spacingL

                                        Label {
                                            textFormat: Text.PlainText
                                            Layout.preferredWidth: 200
                                            text: resultRow.modelData.label
                                            color: Theme.textMuted
                                            wrapMode: Text.Wrap
                                        }

                                        Label {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            text: resultRow.modelData.value
                                            color: Theme.text
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Item {
                implicitHeight: Theme.spacingS
            }
        }
    }

    ConfirmDialog {
        id: confirmDialog

        objectName: "commandConfirm"
        title: page.pending ? page.pending.confirmTitle : ""
        consequence: page.pending ? page.pending.consequence : ""
        acceptText: page.pending ? page.pending.acceptText : ""
        destructive: true
        onAccepted: {
            if (page.pending && page.model)
                page.model.run(page.pending.id);
            page.pending = null;
        }
        onRejected: page.pending = null
    }
}
