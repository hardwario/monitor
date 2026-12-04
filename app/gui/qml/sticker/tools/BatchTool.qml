// The Batch tool of the STICKER Tools page (plan/features/0043-sticker-nfc-gui-tools.md step 3;
// plan/features/0068-sticker-batch-changes-and-device-database.md step A3; ADR-0457 point 1,
// ADR-0465). Two modes:
// - Read: Start / Stop, the list of the STICKERs read (one row per serial, refreshed when placed
//   again), "Export all" (JSON or CSV, native file dialog) and Clear.
// - Change: step 1 "What to change" - the blank configuration form (a filled-in setting is ticked
//   and can be unticked; fill from a template or a file; the alarm table as one selection edited
//   with the alarm wizard; the summary line; nothing invalid can start); step 2 the run - a row per
//   STICKER with its result, the counters, a visual signal per result, Stop and "Export report…".
// No popup: only ConfirmDialog and native file dialogs. Everything comes from StickerBatchViewModel
// and its `form` (StickerConfigViewModel).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: tool

    property StickerBatchViewModel batch: null
    readonly property StickerConfigViewModel form: tool.batch ? tool.batch.form : null
    readonly property bool changeMode: tool.batch !== null && tool.batch.mode === "change"
    // Change mode: the form (step 1) or the run (step 2); the run is shown while it runs.
    property bool showRun: false
    readonly property bool runShown: tool.changeMode && (tool.showRun || (tool.batch !== null && tool.batch.scanning))
    property int pendingDelete: -1
    property errorInfo noError
    // Tests.
    readonly property alias deleteDialog: deleteDialog

    objectName: "batchTool"

    function openAlarmWizard(arguments: var) {
        AppViewModel.launcher.start("sticker-batch-alarm", -1, arguments);
    }

    function resultColor(state: string): color {
        return state === "failed" || state === "unknown" || state === "notConfirmed" ? Theme.error
             : state === "written" || state === "read" ? Theme.success
             : state === "unchanged" ? Theme.accent
             : Theme.text;
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingXl
        anchors.rightMargin: Theme.spacingXl
        anchors.topMargin: Theme.spacingL
        anchors.bottomMargin: Theme.spacingL
        spacing: Theme.spacingM

        // Mode: Read / Change.
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            HButton {
                objectName: "batchModeRead"
                kind: tool.changeMode ? "normal" : "primary"
                enabled: tool.batch !== null && !tool.batch.scanning
                text: qsTr("Read")
                Accessible.description: qsTr("Read the configuration of each STICKER")
                onClicked: tool.batch.mode = "read"
            }

            HButton {
                objectName: "batchModeChange"
                kind: tool.changeMode ? "primary" : "normal"
                enabled: tool.batch !== null && !tool.batch.scanning
                text: qsTr("Change")
                Accessible.description: qsTr("Change selected settings on each STICKER")
                onClicked: tool.batch.mode = "change"
            }

            Label {
                objectName: "batchStatus"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: Theme.spacingM
                text: tool.batch ? tool.batch.statusText : ""
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
            }

            BusyIndicator {
                visible: tool.batch !== null && tool.batch.scanning
                running: visible && !AppViewModel.reducedMotion
                implicitWidth: 24
                implicitHeight: 24
            }
        }

        ErrorPanel {
            objectName: "batchError"
            Layout.fillWidth: true
            visible: tool.batch !== null && tool.batch.error.valid
            error: tool.batch ? tool.batch.error : tool.noError
            compact: true
            tabIndex: -1
        }

        // ---- Change, step 1: what to change ------------------------------------------------
        ColumnLayout {
            objectName: "batchFormStep"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: tool.changeMode && !tool.runShown
            spacing: Theme.spacingS

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingM

                ComboBox {
                    id: templateChoice

                    objectName: "batchTemplate"
                    Layout.preferredWidth: 220
                    enabled: tool.batch !== null && tool.batch.templateNames.length > 0
                    model: tool.batch ? tool.batch.templateNames : []
                    Accessible.name: qsTr("Template")
                }

                HButton {
                    objectName: "batchFillTemplate"
                    enabled: tool.batch !== null && templateChoice.currentIndex >= 0 && tool.form !== null && tool.form.editable
                    text: qsTr("Fill from template")
                    onClicked: tool.batch.fillFromTemplate(templateChoice.currentText)
                }

                HButton {
                    objectName: "batchFillFile"
                    enabled: tool.form !== null && tool.form.editable
                    text: qsTr("Fill from file…")
                    onClicked: fillDialog.open()
                }

                Item {
                    Layout.fillWidth: true
                }
            }

            WarningBanner {
                objectName: "batchFillNotes"
                Layout.fillWidth: true
                visible: tool.form !== null && tool.form.fillNotes.length > 0
                text: tool.form ? tool.form.fillNotes.join("\n") : ""
            }

            ScrollView {
                id: formScroll

                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    width: Math.min(900, formScroll.availableWidth)
                    spacing: Theme.spacingL

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: qsTr("Fill in only what should change. Each STICKER is read first; only the settings that differ are written, and a STICKER that already has them is left alone.")
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                    }

                    ConfigSection {
                        objectName: "batchLorawan"
                        Layout.fillWidth: true
                        rows: tool.form ? tool.form.lorawan : null
                        editable: tool.form !== null && tool.form.editable
                        selectable: true
                    }

                    ConfigSection {
                        objectName: "batchMeasurement"
                        Layout.fillWidth: true
                        rows: tool.form ? tool.form.measurement : null
                        editable: tool.form !== null && tool.form.editable
                        selectable: true
                    }

                    ConfigSection {
                        objectName: "batchSensors"
                        Layout.fillWidth: true
                        rows: tool.form ? tool.form.sensors : null
                        editable: tool.form !== null && tool.form.editable
                        selectable: true

                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: qsTr("1-Wire sensor addresses and slot types are set one STICKER at a time (Tools → 1-Wire slots).")
                            font: Theme.fontUiSmall
                            color: Theme.textMuted
                            wrapMode: Text.Wrap
                        }
                    }

                    ConfigSection {
                        objectName: "batchHistory"
                        Layout.fillWidth: true
                        rows: tool.form ? tool.form.history : null
                        editable: tool.form !== null && tool.form.editable
                        selectable: true

                        RowLayout {
                            Layout.fillWidth: true

                            CheckBox {
                                objectName: "batchHistoryChannelsSelected"
                                checked: tool.form !== null && tool.form.historyChannelsSelected
                                enabled: tool.form !== null && tool.form.editable && checked
                                text: qsTr("Recorded values")
                                onToggled: tool.form.clearHistoryChannels()
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: Theme.spacingS

                            Repeater {
                                model: tool.form ? tool.form.historyChannels : []

                                delegate: CheckBox {
                                    id: channelBox

                                    required property var modelData

                                    objectName: "batchHistoryChannel_" + channelBox.modelData.entry
                                    text: channelBox.modelData.text
                                    checked: channelBox.modelData.checked
                                    enabled: tool.form !== null && tool.form.editable && channelBox.modelData.enabled
                                    onToggled: tool.form.setHistoryChannel(channelBox.modelData.entry, channelBox.checked)
                                }
                            }
                        }
                    }

                    ConfigSection {
                        objectName: "batchAlarms"
                        Layout.fillWidth: true
                        rows: tool.form ? tool.form.alarms : null
                        editable: tool.form !== null && tool.form.editable
                        selectable: true

                        CheckBox {
                            objectName: "batchReplaceAlarms"
                            text: tool.form ? tool.form.replaceAlarmsText : ""
                            checked: tool.form !== null && tool.form.replaceAlarms
                            enabled: tool.form !== null && tool.form.editable
                            onToggled: tool.form.replaceAlarms = checked
                        }

                        Repeater {
                            model: tool.form ? tool.form.alarmList : null

                            delegate: RowLayout {
                                id: alarmRow

                                required property int index
                                required property string title
                                required property string target
                                required property string condition
                                required property bool enabled

                                objectName: "batchAlarmRow_" + alarmRow.index
                                Layout.fillWidth: true
                                spacing: Theme.spacingM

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
                                    objectName: "batchAlarmEnabled_" + alarmRow.index
                                    checked: alarmRow.enabled
                                    enabled: tool.form !== null && tool.form.editable
                                    Accessible.name: qsTr("%1 active").arg(alarmRow.title)
                                    onToggled: tool.form.setAlarmEnabled(alarmRow.index, checked)
                                }

                                HButton {
                                    objectName: "batchAlarmEdit_" + alarmRow.index
                                    enabled: tool.form !== null && tool.form.editable
                                    text: qsTr("Edit")
                                    onClicked: tool.openAlarmWizard({ "mode": "edit", "index": alarmRow.index })
                                }

                                HButton {
                                    objectName: "batchAlarmDelete_" + alarmRow.index
                                    kind: "danger"
                                    enabled: tool.form !== null && tool.form.editable
                                    text: qsTr("Delete")
                                    onClicked: {
                                        tool.pendingDelete = alarmRow.index;
                                        deleteDialog.title = qsTr("Delete %1?").arg(alarmRow.title);
                                        deleteDialog.open();
                                    }
                                }
                            }
                        }

                        HButton {
                            objectName: "batchAlarmAdd"
                            text: qsTr("Add alarm")
                            enabled: tool.form !== null && tool.form.editable && tool.form.canAddAlarm
                            onClicked: tool.openAlarmWizard({ "mode": "add" })
                        }
                    }
                }
            }

            // The summary and Start.
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingM

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        objectName: "batchSelection"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: tool.form ? tool.form.selectionText : ""
                        font: Theme.fontUiStrong
                        color: tool.form !== null && !tool.form.valid ? Theme.error : Theme.text
                        wrapMode: Text.Wrap
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: tool.form ? tool.form.framesText : ""
                        font: Theme.fontUiSmall
                        color: Theme.textMuted
                    }
                }

                HButton {
                    objectName: "batchShowRun"
                    kind: "ghost"
                    visible: tool.batch !== null && tool.batch.count > 0
                    text: qsTr("Results")
                    onClicked: tool.showRun = true
                }

                HButton {
                    objectName: "batchChangeStart"
                    kind: "primary"
                    enabled: tool.batch !== null && tool.batch.canStart
                    text: qsTr("Start")
                    Accessible.description: qsTr("Changes the selected settings on each STICKER placed on the reader")
                    onClicked: {
                        tool.showRun = true;
                        tool.batch.start();
                    }
                }
            }
        }

        // ---- Read, and Change step 2: the run ----------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            visible: !tool.changeMode || tool.runShown
            spacing: Theme.spacingM

            HButton {
                objectName: "batchStart"
                kind: "primary"
                visible: tool.batch !== null && !tool.batch.scanning
                enabled: tool.batch !== null && tool.batch.canStart
                text: tool.changeMode ? qsTr("Start") : qsTr("Start scanning")
                onClicked: tool.batch.start()
            }

            HButton {
                objectName: "batchStop"
                visible: tool.batch !== null && tool.batch.scanning
                text: qsTr("Stop")
                onClicked: tool.batch.stop()
            }

            HButton {
                objectName: "batchEditSelection"
                kind: "ghost"
                visible: tool.changeMode && tool.batch !== null && !tool.batch.scanning
                text: qsTr("Change the selection")
                onClicked: tool.showRun = false
            }

            Label {
                objectName: "batchCounters"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: tool.changeMode
                text: tool.batch ? tool.batch.countersText : ""
                font: Theme.fontUiStrong
                color: Theme.text
                horizontalAlignment: Text.AlignRight
            }
        }

        // Change: the visual signal of the latest result (so the screen need not be read).
        Rectangle {
            id: signal

            objectName: "batchSignal"
            Layout.fillWidth: true
            visible: tool.runShown && tool.batch !== null && tool.batch.lastResult !== ""
            implicitHeight: signalLabel.implicitHeight + 2 * Theme.spacingM
            radius: Theme.radiusM
            color: tool.resultColor(tool.batch ? tool.batch.lastResult : "")
            opacity: 1

            Label {
                id: signalLabel

                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: !tool.batch ? ""
                      : tool.batch.lastResult === "written" ? qsTr("Changed")
                      : tool.batch.lastResult === "unchanged" ? qsTr("Already set")
                      : tool.batch.lastResult === "notConfirmed" ? qsTr("Not confirmed")
                      : qsTr("Failed")
                font: Theme.fontTitle
                color: Theme.onAccent
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
            }

            SequentialAnimation {
                id: flash

                NumberAnimation { target: signal; property: "opacity"; to: 0.35; duration: 120 }
                NumberAnimation { target: signal; property: "opacity"; to: 1; duration: 240 }
            }

            Connections {
                target: tool.batch

                function onResultCountChanged() {
                    if (!AppViewModel.reducedMotion)
                        flash.restart();
                }
            }
        }

        // The STICKERs of this run.
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !tool.changeMode || tool.runShown
            color: Theme.bg
            radius: Theme.radiusM
            border.color: Theme.border

            ListView {
                id: list

                objectName: "batchList"
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                model: tool.batch ? tool.batch.devices : null
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}

                header: RowLayout {
                    width: list.width
                    spacing: Theme.spacingM

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 120
                        Layout.margins: Theme.spacingS
                        Layout.leftMargin: Theme.spacingM
                        text: qsTr("Serial number")
                        font: Theme.fontUiStrong
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 140
                        text: qsTr("Name")
                        font: Theme.fontUiStrong
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 70
                        text: qsTr("Firmware")
                        font: Theme.fontUiStrong
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: qsTr("Result")
                        font: Theme.fontUiStrong
                        color: Theme.textMuted
                    }
                }

                delegate: RowLayout {
                    id: deviceRow

                    required property int index
                    required property string serial
                    required property string name
                    required property string firmware
                    required property string state
                    required property string status
                    required property string hint

                    objectName: "batchRow_" + (deviceRow.serial !== "" ? deviceRow.serial : "unknown" + deviceRow.index)
                    width: list.width
                    spacing: Theme.spacingM

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 120
                        Layout.margins: Theme.spacingS
                        Layout.leftMargin: Theme.spacingM
                        Layout.alignment: Qt.AlignTop
                        text: deviceRow.serial !== "" ? deviceRow.serial : qsTr("Unknown")
                        font: Theme.fontMono
                        color: Theme.text
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 140
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: Theme.spacingS
                        text: deviceRow.name
                        color: Theme.text
                        elide: Text.ElideRight
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 70
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: Theme.spacingS
                        text: deviceRow.firmware
                        color: Theme.textMuted
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.spacingS
                        Layout.bottomMargin: Theme.spacingS
                        spacing: 2

                        Label {
                            objectName: "batchRowStatus_" + (deviceRow.serial !== "" ? deviceRow.serial : "unknown" + deviceRow.index)
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: deviceRow.status
                            color: tool.resultColor(deviceRow.state)
                            wrapMode: Text.Wrap
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            visible: deviceRow.hint !== ""
                            text: qsTr("What to do: %1").arg(deviceRow.hint)
                            font: Theme.fontUiSmall
                            color: Theme.textMuted
                            wrapMode: Text.Wrap
                        }
                    }
                }

                EmptyState {
                    anchors.centerIn: parent
                    width: Math.min(480, list.width - 2 * Theme.spacingL)
                    visible: list.count === 0
                    headline: tool.changeMode ? qsTr("No STICKERs changed yet") : qsTr("No STICKERs read yet")
                    text: tool.changeMode ? qsTr("Place the first STICKER on the reader.")
                                          : qsTr("Start scanning, then place the STICKERs on the reader one after another.")
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !tool.changeMode || tool.runShown
            spacing: Theme.spacingM

            Label {
                objectName: "batchCount"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: tool.batch ? qsTr("STICKERs listed: %1 (at most 1000)").arg(tool.batch.count) : ""
                color: Theme.textMuted
            }

            HButton {
                objectName: "batchClear"
                kind: "ghost"
                enabled: tool.batch !== null && !tool.batch.scanning && tool.batch.count > 0
                text: qsTr("Clear list")
                onClicked: tool.batch.clear()
            }

            HButton {
                objectName: "batchExport"
                visible: !tool.changeMode
                enabled: tool.batch !== null && tool.batch.canExport
                text: qsTr("Export all…")
                onClicked: {
                    exportDialog.selectedFile = exportDialog.currentFolder + "/" + tool.batch.exportFileName;
                    exportDialog.open();
                }
            }

            HButton {
                objectName: "batchExportReport"
                visible: tool.changeMode
                enabled: tool.batch !== null && tool.batch.canExportReport
                text: qsTr("Export report…")
                onClicked: {
                    reportDialog.selectedFile = reportDialog.currentFolder + "/" + tool.batch.reportFileName;
                    reportDialog.open();
                }
            }
        }
    }

    FileDialog {
        id: exportDialog

        title: qsTr("Export the configurations")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("JSON files (*.json)"), qsTr("CSV files (*.csv)")]
        onAccepted: tool.batch.exportAll(exportDialog.selectedFile)
    }

    FileDialog {
        id: reportDialog

        title: qsTr("Export the report")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("CSV files (*.csv)")]
        onAccepted: tool.batch.exportReport(reportDialog.selectedFile)
    }

    FileDialog {
        id: fillDialog

        title: qsTr("Fill from a configuration file")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Configuration files (*.json *.csv)")]
        onAccepted: tool.batch.fillFromFile(fillDialog.selectedFile)
    }

    ConfirmDialog {
        id: deleteDialog

        objectName: "batchAlarmDeleteDialog"
        consequence: qsTr("The alarm is removed from the alarms the batch writes.")
        acceptText: qsTr("Delete")
        destructive: true
        onAccepted: {
            if (tool.form && tool.pendingDelete >= 0)
                tool.form.deleteAlarm(tool.pendingDelete);
            tool.pendingDelete = -1;
        }
        onRejected: tool.pendingDelete = -1
    }
}
