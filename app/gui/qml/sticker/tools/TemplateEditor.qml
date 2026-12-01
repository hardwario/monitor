// The template editor of the STICKER templates page (plan/features/0043-sticker-nfc-gui-tools.md
// step 2; ADR-0457 points 4 and 5): the 0042 Configuration form in template mode (only the fields
// a template carries; an emptied number field leaves the template), the migration notice of an
// older template, the alarms (Add / Edit open the alarm wizard on the global wizard instance,
// "sticker-template-alarm"; Delete asks), and the pinned bar with Save. Back with unsaved changes
// asks (Discard / Stay). Part of the page, no dialog. Everything comes from
// StickerTemplatesViewModel and its `editor` (StickerConfigViewModel).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: editorView

    property StickerTemplatesViewModel templates: null
    readonly property StickerConfigViewModel form: editorView.templates ? editorView.templates.editor : null
    property int pendingDelete: -1
    // Tests.
    readonly property alias discardDialog: discardDialog
    readonly property alias deleteDialog: deleteDialog

    objectName: "templateEditor"

    function openAlarmWizard(arguments: var) {
        AppViewModel.launcher.start("sticker-template-alarm", -1, arguments);
    }

    Connections {
        target: editorView.templates

        function onDiscardConfirmationNeeded(text: string) {
            discardDialog.body = text;
            discardDialog.open();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.spacingM
            Layout.leftMargin: Theme.spacingXl
            spacing: Theme.spacingM

            HButton {
                objectName: "templateEditorBack"
                kind: "ghost"
                text: qsTr("Back")
                iconName: "up"
                Accessible.description: qsTr("Back to the list of templates")
                onClicked: editorView.templates.closeEditor(false)
            }

            Label {
                objectName: "templateEditorTitle"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: editorView.templates ? qsTr("Template: %1").arg(editorView.templates.editingName) : ""
                font: Theme.fontTitle
                color: Theme.text
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }

        ScrollView {
            id: scroll

            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ColumnLayout {
                x: Theme.spacingXl
                width: Math.min(900, scroll.availableWidth - 2 * Theme.spacingXl)
                spacing: Theme.spacingL

                Item {
                    implicitHeight: Theme.spacingXs
                }

                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("A template carries only the values set here. Empty a number to leave it out; applying the template changes only these settings.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }

                WarningBanner {
                    objectName: "templateEditorNotes"
                    Layout.fillWidth: true
                    visible: editorView.templates !== null && editorView.templates.editorNotes.length > 0
                    text: editorView.templates ? qsTr("This template comes from older firmware and was converted:") + "\n" + editorView.templates.editorNotes.join("\n") : ""
                }

                ConfigSection {
                    objectName: "templateLorawan"
                    Layout.fillWidth: true
                    visible: editorView.form !== null && editorView.form.lorawan.count > 0
                    rows: editorView.form ? editorView.form.lorawan : null
                    editable: editorView.form !== null && editorView.form.editable
                }

                ConfigSection {
                    objectName: "templateMeasurement"
                    Layout.fillWidth: true
                    visible: editorView.form !== null && editorView.form.measurement.count > 0
                    rows: editorView.form ? editorView.form.measurement : null
                    editable: editorView.form !== null && editorView.form.editable
                }

                ConfigSection {
                    objectName: "templateSensors"
                    Layout.fillWidth: true
                    visible: editorView.form !== null && editorView.form.sensors.count > 0
                    rows: editorView.form ? editorView.form.sensors : null
                    editable: editorView.form !== null && editorView.form.editable
                }

                ConfigSection {
                    objectName: "templateHistory"
                    Layout.fillWidth: true
                    visible: editorView.form !== null
                    rows: editorView.form ? editorView.form.history : null
                    editable: editorView.form !== null && editorView.form.editable

                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Recorded values")
                        font: Theme.fontUiStrong
                        color: Theme.text
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: Theme.spacingS

                        Repeater {
                            model: editorView.form ? editorView.form.historyChannels : []

                            delegate: CheckBox {
                                id: channelBox

                                required property var modelData

                                objectName: "templateHistoryChannel_" + channelBox.modelData.entry
                                text: channelBox.modelData.text
                                checked: channelBox.modelData.checked
                                enabled: editorView.form !== null && editorView.form.editable && channelBox.modelData.enabled
                                onToggled: editorView.form.setHistoryChannel(channelBox.modelData.entry, channelBox.checked)
                            }
                        }
                    }
                }

                ConfigSection {
                    objectName: "templateAlarms"
                    Layout.fillWidth: true
                    visible: editorView.form !== null
                    rows: editorView.form ? editorView.form.alarms : null
                    editable: editorView.form !== null && editorView.form.editable

                    Repeater {
                        model: editorView.form ? editorView.form.alarmList : null

                        delegate: RowLayout {
                            id: alarmRow

                            required property int index
                            required property string title
                            required property string target
                            required property string condition
                            required property bool enabled
                            required property bool changed

                            objectName: "templateAlarmRow_" + alarmRow.index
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
                                    text: alarmRow.title
                                    font: Theme.fontUiStrong
                                    color: Theme.text
                                }

                                Label {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: alarmRow.condition === "" ? alarmRow.target
                                          : qsTr("%1 · %2").arg(alarmRow.target).arg(alarmRow.condition)
                                    color: Theme.textMuted
                                    wrapMode: Text.Wrap
                                }
                            }

                            Switch {
                                objectName: "templateAlarmEnabled_" + alarmRow.index
                                checked: alarmRow.enabled
                                Accessible.name: qsTr("%1 active").arg(alarmRow.title)
                                onToggled: editorView.form.setAlarmEnabled(alarmRow.index, checked)
                            }

                            HButton {
                                objectName: "templateAlarmEdit_" + alarmRow.index
                                text: qsTr("Edit")
                                onClicked: editorView.openAlarmWizard({ "mode": "edit", "index": alarmRow.index })
                            }

                            HButton {
                                objectName: "templateAlarmDelete_" + alarmRow.index
                                kind: "danger"
                                text: qsTr("Delete")
                                onClicked: {
                                    editorView.pendingDelete = alarmRow.index;
                                    deleteDialog.title = qsTr("Delete %1?").arg(alarmRow.title);
                                    deleteDialog.open();
                                }
                            }
                        }
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: editorView.form !== null && editorView.form.alarmList.count === 0
                        text: qsTr("No alarms in this template.")
                        color: Theme.textMuted
                    }

                    HButton {
                        objectName: "templateAlarmAdd"
                        text: qsTr("Add alarm")
                        enabled: editorView.form !== null && editorView.form.canAddAlarm
                        onClicked: editorView.openAlarmWizard({ "mode": "add" })
                    }
                }

                Item {
                    implicitHeight: Theme.spacingS
                }
            }
        }

        // The pinned bar.
        Rectangle {
            objectName: "templateEditorBar"
            Layout.fillWidth: true
            implicitHeight: barRow.implicitHeight + 2 * Theme.spacingM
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

                x: Theme.spacingXl
                width: parent.width - 2 * Theme.spacingXl
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.spacingM

                Label {
                    objectName: "templateEditorChanges"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: editorView.templates !== null && editorView.templates.editErrorText !== ""
                          ? editorView.templates.editErrorText
                          : editorView.form ? editorView.form.changesText : ""
                    color: editorView.templates !== null && editorView.templates.editErrorText !== "" ? Theme.warning : Theme.text
                    elide: Text.ElideRight
                }

                HButton {
                    objectName: "templateEditorRevert"
                    text: qsTr("Revert")
                    enabled: editorView.form !== null && editorView.form.canRevert
                    onClicked: editorView.form.revert()
                }

                HButton {
                    objectName: "templateEditorSave"
                    kind: "primary"
                    text: qsTr("Save template")
                    enabled: editorView.templates !== null && editorView.templates.canSaveEdit
                    onClicked: editorView.templates.saveEdit()
                }
            }
        }
    }

    Connections {
        target: editorView.form

        function onDiscardConfirmationNeeded(action: string, text: string) {
            revertDialog.body = text;
            revertDialog.open();
        }
    }

    ConfirmDialog {
        id: discardDialog

        objectName: "templateDiscardDialog"
        title: qsTr("Discard the changes?")
        acceptText: qsTr("Discard")
        rejectText: qsTr("Stay")
        destructive: true
        onAccepted: editorView.templates.closeEditor(true)
    }

    ConfirmDialog {
        id: revertDialog

        objectName: "templateRevertDialog"
        title: qsTr("Discard the changes?")
        acceptText: qsTr("Discard")
        rejectText: qsTr("Stay")
        destructive: true
        onAccepted: editorView.form.confirmDiscard("revert")
    }

    ConfirmDialog {
        id: deleteDialog

        objectName: "templateAlarmDeleteDialog"
        consequence: qsTr("The alarm is removed from the template when you save it.")
        acceptText: qsTr("Delete")
        destructive: true
        onAccepted: {
            if (editorView.form && editorView.pendingDelete >= 0)
                editorView.form.deleteAlarm(editorView.pendingDelete);
            editorView.pendingDelete = -1;
        }
        onRejected: editorView.pendingDelete = -1
    }
}
