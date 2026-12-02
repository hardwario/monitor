// The Configuration page of a STICKER tab (plan/features/0042-sticker-nfc-gui-core.md,
// "Configuration page", step 5; ADR-0411, ADR-0456): "Read from device" fills the form; the
// sections LoRaWAN, Measurement & reporting, Sensors, History (recorded values and the coverage
// estimate), Alarms (the rules; Add and Edit open the alarm wizard in the tab's wizard view,
// Delete asks with ConfirmDialog) and Keys (masked until shown). Changed fields are highlighted; the
// pinned bar has "Save to device", "Revert to read values" and the size of the write in NFC
// messages. The unsaved-changes question (Discard / Stay) comes from StickerConfigViewModel.
// Plan 0043 step 4: the bar's "Export…" / "Import…" write and read a Manager config file (native
// file dialogs); an import fills the form only and shows what the migration changed.
// Everything comes from the view model; gets `tab` and `vm` from the PageHost (page contract).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: page

    property DeviceTabViewModel tab
    property StickerConfigViewModel vm
    // The last view model (the PageHost resets `vm` while a closed tab's page is torn down).
    property StickerConfigViewModel model: null
    property string pendingAction: "" // of the discard question
    property int pendingDelete: -1    // the alarm waiting for the delete confirmation
    property errorInfo noError
    // Tests.
    readonly property alias discardDialog: discardDialog
    readonly property alias deleteDialog: deleteDialog
    readonly property alias actionBar: actionBar

    Binding on model {
        value: page.vm
        when: page.vm !== null
        restoreMode: Binding.RestoreNone
    }

    objectName: "stickerConfigPage"

    function openAlarmWizard(arguments: var) {
        AppViewModel.launcher.start("sticker-alarm", -1, arguments);
    }

    Connections {
        target: page.model

        function onDiscardConfirmationNeeded(action: string, text: string) {
            page.pendingAction = action;
            discardDialog.body = text;
            discardDialog.open();
        }
    }

    ScrollView {
        id: scroll

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: actionBar.top
        visible: page.model !== null
        contentWidth: availableWidth

        ColumnLayout {
            x: Theme.spacingXl
            width: Math.min(900, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingS
            }

            WarningBanner {
                objectName: "configAbsent"
                Layout.fillWidth: true
                visible: page.tab !== null && page.tab.sticker.state === StickerTabViewModel.Absent
                text: page.tab !== null ? page.tab.sticker.statusText : ""
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingM

                Label {
                    objectName: "configStatus"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: page.model === null ? ""
                          : page.model.reading ? qsTr("Reading the configuration…")
                          : page.model.saving ? qsTr("Saving the configuration to the STICKER…")
                          : page.model.statusText
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                }

                BusyIndicator {
                    visible: page.model !== null && (page.model.reading || page.model.saving)
                    running: visible && !AppViewModel.reducedMotion
                    implicitWidth: 24
                    implicitHeight: 24
                }

                HButton {
                    objectName: "configRead"
                    text: qsTr("Read from device")
                    enabled: page.model !== null && page.model.canRead
                    onClicked: page.model.readFromDevice()
                }
            }

            WarningBanner {
                objectName: "configImportNotes"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.importNotes.length > 0
                text: page.model ? qsTr("The file comes from older firmware and was converted:") + "\n" + page.model.importNotes.join("\n") : ""
                actionText: qsTr("Got it")
                onActionTriggered: page.model.dismissImportNotes()
            }

            ErrorPanel {
                objectName: "configError"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.error.valid
                error: page.model ? page.model.error : page.noError
                compact: true
                tabIndex: -1
            }

            EmptyState {
                objectName: "configEmpty"
                Layout.fillWidth: true
                visible: page.model !== null && !page.model.hasForm && !page.model.reading
                headline: qsTr("No configuration read yet")
                text: qsTr("Place the STICKER on the reader and read its configuration.")
            }

            ConfigSection {
                objectName: "configLorawan"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.hasForm
                rows: page.model ? page.model.lorawan : null
                editable: page.model !== null && page.model.editable
            }

            ConfigSection {
                objectName: "configMeasurement"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.hasForm
                rows: page.model ? page.model.measurement : null
                editable: page.model !== null && page.model.editable
            }

            ConfigSection {
                objectName: "configSensors"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.hasForm
                rows: page.model ? page.model.sensors : null
                editable: page.model !== null && page.model.editable
            }

            ConfigSection {
                objectName: "configHistory"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.hasForm
                rows: page.model ? page.model.history : null
                editable: page.model !== null && page.model.editable

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacingM

                    Rectangle {
                        Layout.fillHeight: true
                        implicitWidth: 3
                        radius: 1
                        color: page.model !== null && page.model.historyChannelsChanged ? Theme.accent : "transparent"
                    }

                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Recorded values")
                        font: Theme.fontUiStrong
                        color: Theme.text
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    Repeater {
                        model: page.model ? page.model.historyChannels : []

                        delegate: CheckBox {
                            id: channelBox

                            required property var modelData

                            objectName: "historyChannel_" + channelBox.modelData.entry
                            text: channelBox.modelData.text
                            checked: channelBox.modelData.checked
                            enabled: page.model !== null && page.model.editable && channelBox.modelData.enabled
                            onToggled: page.model.setHistoryChannel(channelBox.modelData.entry, channelBox.checked)
                        }
                    }
                }

                Label {
                    objectName: "historyCoverage"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: page.model ? page.model.coverageText : ""
                    color: Theme.text
                    wrapMode: Text.Wrap
                }

                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: page.model ? page.model.coverageDetail : ""
                    font: Theme.fontUiSmall
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }
            }

            ConfigSection {
                objectName: "configAlarms"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.hasForm
                rows: page.model ? page.model.alarms : null
                editable: page.model !== null && page.model.editable

                Repeater {
                    model: page.model ? page.model.alarmList : null

                    delegate: RowLayout {
                        id: alarmRow

                        required property int index
                        required property string title
                        required property string target
                        required property string condition
                        required property bool enabled
                        required property bool changed
                        required property bool deleted
                        required property bool stale

                        objectName: "alarmRow_" + alarmRow.index
                        Layout.fillWidth: true
                        spacing: Theme.spacingM

                        Rectangle {
                            Layout.fillHeight: true
                            implicitWidth: 3
                            radius: 1
                            color: alarmRow.changed ? Theme.accent : "transparent"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: alarmRow.deleted ? qsTr("%1 (deleted)").arg(alarmRow.title) : alarmRow.title
                                font: Theme.fontUiStrong
                                color: alarmRow.deleted ? Theme.textMuted : Theme.text
                            }

                            Label {
                                objectName: "alarmCondition_" + alarmRow.index
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: alarmRow.condition === "" ? alarmRow.target
                                      : qsTr("%1 · %2").arg(alarmRow.target).arg(alarmRow.condition)
                                color: Theme.textMuted
                                wrapMode: Text.Wrap
                            }

                            Label {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                visible: alarmRow.stale && !alarmRow.deleted
                                text: qsTr("The slot expects another sensor type now: this alarm is not evaluated.")
                                font: Theme.fontUiSmall
                                color: Theme.warning
                                wrapMode: Text.Wrap
                            }
                        }

                        Switch {
                            objectName: "alarmEnabled_" + alarmRow.index
                            visible: !alarmRow.deleted
                            enabled: page.model !== null && page.model.editable
                            checked: alarmRow.enabled
                            Accessible.name: qsTr("%1 active").arg(alarmRow.title)
                            onToggled: page.model.setAlarmEnabled(alarmRow.index, checked)
                        }

                        HButton {
                            objectName: "alarmEdit_" + alarmRow.index
                            visible: !alarmRow.deleted
                            enabled: page.model !== null && page.model.hasForm && !page.model.saving
                            text: qsTr("Edit")
                            onClicked: page.openAlarmWizard({ "mode": "edit", "index": alarmRow.index })
                        }

                        HButton {
                            objectName: "alarmDelete_" + alarmRow.index
                            visible: !alarmRow.deleted
                            enabled: page.model !== null && page.model.editable
                            kind: "danger"
                            text: qsTr("Delete")
                            onClicked: {
                                page.pendingDelete = alarmRow.index;
                                deleteDialog.title = qsTr("Delete %1?").arg(alarmRow.title);
                                deleteDialog.open();
                            }
                        }
                    }
                }

                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: page.model !== null && page.model.alarmList.count === 0
                    text: qsTr("No alarms.")
                    color: Theme.textMuted
                }

                HButton {
                    objectName: "alarmAdd"
                    text: qsTr("Add alarm")
                    enabled: page.model !== null && page.model.canAddAlarm
                    onClicked: page.openAlarmWizard({ "mode": "add" })
                }
            }

            ConfigSection {
                objectName: "configKeys"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.hasForm
                rows: page.model ? page.model.keys : null
                editable: page.model !== null && page.model.editable
            }

            Item {
                implicitHeight: Theme.spacingS
            }
        }
    }

    // The pinned action bar.
    Rectangle {
        id: actionBar

        objectName: "configActionBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        visible: page.model !== null && page.model.hasForm
        height: actionBar.visible ? barRow.implicitHeight + 2 * Theme.spacingM : 0
        color: Theme.surface

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Theme.border
        }

        RowLayout {
            id: barRow

            objectName: "configActionRow"
            x: Theme.spacingXl
            width: actionBar.width - 2 * Theme.spacingXl
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.spacingM

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Label {
                    objectName: "configChanges"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: page.model ? page.model.changesText : ""
                    color: Theme.text
                    elide: Text.ElideRight
                }

                Label {
                    objectName: "configFrames"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: page.model ? page.model.framesText : ""
                    font: Theme.fontUiSmall
                    color: Theme.textMuted
                    elide: Text.ElideRight
                }
            }

            HButton {
                objectName: "configExport"
                kind: "ghost"
                text: qsTr("Export…")
                enabled: page.model !== null && page.model.canExport
                Accessible.description: qsTr("Writes the configuration read from the STICKER to a file (without the LoRaWAN keys).")
                onClicked: {
                    configExportDialog.selectedFile = configExportDialog.currentFolder + "/" + page.model.exportFileName;
                    configExportDialog.open();
                }
            }

            HButton {
                objectName: "configImport"
                kind: "ghost"
                text: qsTr("Import…")
                enabled: page.model !== null && page.model.canImport
                Accessible.description: qsTr("Fills the form from a configuration file; nothing is sent until “Save to device”.")
                onClicked: configImportDialog.open()
            }

            HButton {
                objectName: "configRevert"
                text: qsTr("Revert to read values")
                enabled: page.model !== null && page.model.canRevert
                onClicked: page.model.revert()
            }

            HButton {
                objectName: "configSave"
                kind: "primary"
                text: qsTr("Save to device")
                enabled: page.model !== null && page.model.canSave
                Accessible.description: qsTr("Writes the changed settings; the STICKER restarts.")
                onClicked: page.model.save()
            }
        }
    }

    FileDialog {
        id: configExportDialog

        title: qsTr("Export the configuration")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("JSON files (*.json)"), qsTr("CSV files (*.csv)")]
        onAccepted: page.model.exportToFile(configExportDialog.selectedFile)
    }

    FileDialog {
        id: configImportDialog

        title: qsTr("Import a configuration")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Configuration files (*.json *.csv)"), qsTr("All files (*)")]
        onAccepted: page.model.importFromFile(configImportDialog.selectedFile)
    }

    ConfirmDialog {
        id: discardDialog

        objectName: "configDiscardDialog"
        title: qsTr("Discard the changes?")
        acceptText: qsTr("Discard")
        rejectText: qsTr("Stay")
        destructive: true
        onAccepted: {
            if (page.model)
                page.model.confirmDiscard(page.pendingAction);
            page.pendingAction = "";
        }
        onRejected: page.pendingAction = ""
    }

    ConfirmDialog {
        id: deleteDialog

        objectName: "alarmDeleteDialog"
        consequence: qsTr("The alarm is removed from the configuration; the STICKER keeps it until “Save to device”.")
        acceptText: qsTr("Delete")
        destructive: true
        onAccepted: {
            if (page.model && page.pendingDelete >= 0)
                page.model.deleteAlarm(page.pendingDelete);
            page.pendingDelete = -1;
        }
        onRejected: page.pendingDelete = -1
    }
}
