// "Scan many", a tool of the STICKER Tools page (plan/features/0043-sticker-nfc-gui-tools.md step
// 3; ADR-0457 point 1): Start / Stop, the optional template applied to each STICKER, the list of
// the STICKERs read (one row per serial, refreshed when placed again) with the result of each,
// "Export all" (JSON or CSV, native file dialog) and Clear. Everything comes from
// StickerBatchViewModel.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: tool

    property StickerBatchViewModel batch: null
    property errorInfo noError

    objectName: "batchTool"

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingXl
        anchors.rightMargin: Theme.spacingXl
        anchors.topMargin: Theme.spacingL
        anchors.bottomMargin: Theme.spacingL
        spacing: Theme.spacingM

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            HButton {
                objectName: "batchStart"
                kind: "primary"
                visible: tool.batch !== null && !tool.batch.scanning
                enabled: tool.batch !== null && tool.batch.canStart
                text: qsTr("Start scanning")
                onClicked: tool.batch.start()
            }

            HButton {
                objectName: "batchStop"
                visible: tool.batch !== null && tool.batch.scanning
                text: qsTr("Stop")
                onClicked: tool.batch.stop()
            }

            BusyIndicator {
                visible: tool.batch !== null && tool.batch.scanning
                running: visible && !AppViewModel.reducedMotion
                implicitWidth: 24
                implicitHeight: 24
            }

            Label {
                objectName: "batchStatus"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: tool.batch ? tool.batch.statusText : ""
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            CheckBox {
                objectName: "batchApplyTemplate"
                text: qsTr("Apply a template to each STICKER")
                enabled: tool.batch !== null && !tool.batch.scanning && tool.batch.templateNames.length > 0
                checked: tool.batch !== null && tool.batch.applyTemplate
                onToggled: tool.batch.applyTemplate = checked
            }

            ComboBox {
                objectName: "batchTemplate"
                Layout.preferredWidth: 260
                enabled: tool.batch !== null && !tool.batch.scanning && tool.batch.applyTemplate
                model: tool.batch ? tool.batch.templateNames : []
                currentIndex: tool.batch ? tool.batch.templateNames.indexOf(tool.batch.templateName) : -1
                Accessible.name: qsTr("Template")
                onActivated: index => tool.batch.templateName = tool.batch.templateNames[index]
            }

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: tool.batch !== null && tool.batch.templateNames.length === 0
                text: qsTr("No templates yet: create them on the STICKER templates page.")
                font: Theme.fontUiSmall
                color: Theme.textMuted
                wrapMode: Text.Wrap
            }
        }

        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: tool.batch !== null && tool.batch.applyTemplate
            text: qsTr("Each STICKER saves the template and restarts after it was read.")
            font: Theme.fontUiSmall
            color: Theme.warning
            wrapMode: Text.Wrap
        }

        ErrorPanel {
            objectName: "batchError"
            Layout.fillWidth: true
            visible: tool.batch !== null && tool.batch.error.valid
            error: tool.batch ? tool.batch.error : tool.noError
            compact: true
            tabIndex: -1
        }

        // The STICKERs of this scan.
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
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
                        Layout.preferredWidth: 160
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

                    objectName: "batchRow_" + deviceRow.serial
                    width: list.width
                    spacing: Theme.spacingM

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 120
                        Layout.margins: Theme.spacingS
                        Layout.leftMargin: Theme.spacingM
                        text: deviceRow.serial
                        font: Theme.fontMono
                        color: Theme.text
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 160
                        text: deviceRow.name
                        color: Theme.text
                        elide: Text.ElideRight
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 70
                        text: deviceRow.firmware
                        color: Theme.textMuted
                    }

                    Label {
                        objectName: "batchRowStatus_" + deviceRow.serial
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: deviceRow.status
                        color: deviceRow.state === "failed" || deviceRow.state === "unknown" ? Theme.error
                               : deviceRow.state === "read" || deviceRow.state === "applied" ? Theme.success
                               : Theme.text
                        wrapMode: Text.Wrap
                    }
                }

                EmptyState {
                    anchors.centerIn: parent
                    width: Math.min(480, list.width - 2 * Theme.spacingL)
                    visible: list.count === 0
                    headline: qsTr("No STICKERs read yet")
                    text: qsTr("Start scanning, then place the STICKERs on the reader one after another.")
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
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
                enabled: tool.batch !== null && tool.batch.canExport
                text: qsTr("Export all…")
                onClicked: {
                    exportDialog.selectedFile = exportDialog.currentFolder + "/" + tool.batch.exportFileName;
                    exportDialog.open();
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
}
