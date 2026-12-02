// "History", a tool of the STICKER Tools page (plan/features/0043-sticker-nfc-gui-tools.md step 5;
// ADR-0457 point 1): "Read history" pages through the history with progress and Cancel; then a
// summary card, one chart per value (QtQuick Shapes) and the table newest first (≤ 4000 records);
// "Export CSV" (native file dialog). The download continues while another page or tab is shown.
// Everything comes from StickerHistoryViewModel.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: tool

    property StickerHistoryViewModel history: null
    property errorInfo noError

    objectName: "historyTool"

    ScrollView {
        id: scroll

        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            x: Theme.spacingXl
            width: Math.min(1000, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingXs
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingM

                HButton {
                    objectName: "historyRead"
                    kind: "primary"
                    enabled: tool.history !== null && tool.history.canStart
                    text: tool.history !== null && tool.history.hasData ? qsTr("Read again") : qsTr("Read history")
                    onClicked: tool.history.start()
                }

                Label {
                    objectName: "historyStatus"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: tool.history ? tool.history.statusText : ""
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }

                HButton {
                    objectName: "historyExport"
                    enabled: tool.history !== null && tool.history.hasData && !tool.history.running
                    text: qsTr("Export CSV…")
                    onClicked: {
                        exportDialog.selectedFile = exportDialog.currentFolder + "/" + tool.history.exportFileName;
                        exportDialog.open();
                    }
                }
            }

            // The download.
            Rectangle {
                objectName: "historyProgress"
                Layout.fillWidth: true
                visible: tool.history !== null && tool.history.running
                implicitHeight: progressColumn.implicitHeight + 2 * Theme.spacingL
                radius: Theme.radiusM
                color: Theme.accentSoft
                border.color: Theme.border

                ColumnLayout {
                    id: progressColumn

                    anchors.fill: parent
                    anchors.margins: Theme.spacingL
                    spacing: Theme.spacingS

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.spacingM

                        Label {
                            objectName: "historyProgressText"
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: tool.history ? tool.history.progressText : ""
                            color: Theme.text
                            wrapMode: Text.Wrap
                            Accessible.role: Accessible.StatusBar
                            Accessible.name: text
                        }

                        HButton {
                            objectName: "historyCancel"
                            text: qsTr("Cancel")
                            onClicked: tool.history.cancel()
                        }
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: tool.history !== null && tool.history.progress < 0
                        value: tool.history !== null && tool.history.progress >= 0 ? tool.history.progress : 0
                    }
                }
            }

            ErrorPanel {
                objectName: "historyError"
                Layout.fillWidth: true
                visible: tool.history !== null && tool.history.error.valid
                error: tool.history ? tool.history.error : tool.noError
                compact: true
                tabIndex: -1
            }

            EmptyState {
                Layout.fillWidth: true
                visible: tool.history !== null && !tool.history.hasData && !tool.history.running
                headline: qsTr("No history read yet")
                text: qsTr("Reading the whole history can take a few minutes; keep the STICKER on the reader.")
            }

            // The summary card.
            FlashCard {
                objectName: "historySummary"
                Layout.fillWidth: true
                visible: tool.history !== null && tool.history.hasData
                title: qsTr("Summary")

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.spacingL
                    rowSpacing: Theme.spacingXs

                    Repeater {
                        model: tool.history ? tool.history.summaryRows : []

                        delegate: Label {
                            required property var modelData
                            required property int index

                            textFormat: Text.PlainText
                            Layout.row: index
                            Layout.column: 0
                            text: modelData.label
                            color: Theme.textMuted
                        }
                    }

                    Repeater {
                        model: tool.history ? tool.history.summaryRows : []

                        delegate: Label {
                            required property var modelData
                            required property int index

                            textFormat: Text.PlainText
                            Layout.row: index
                            Layout.column: 1
                            Layout.fillWidth: true
                            text: modelData.value
                            color: Theme.text
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // One chart per value.
            Repeater {
                model: tool.history ? tool.history.series : null

                delegate: HistoryChart {
                    Layout.fillWidth: true
                }
            }

            // The records, newest first.
            Rectangle {
                objectName: "historyTable"
                Layout.fillWidth: true
                visible: tool.history !== null && tool.history.hasData
                implicitHeight: 360
                color: Theme.bg
                radius: Theme.radiusM
                border.color: Theme.border

                ListView {
                    id: table

                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    model: tool.history ? tool.history.table : null
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}

                    header: Row {
                        spacing: Theme.spacingM
                        leftPadding: Theme.spacingM

                        Label {
                            textFormat: Text.PlainText
                            width: 150
                            topPadding: Theme.spacingS
                            bottomPadding: Theme.spacingS
                            text: qsTr("Time")
                            font: Theme.fontUiStrong
                            color: Theme.textMuted
                        }

                        Repeater {
                            model: tool.history ? tool.history.columnTitles : []

                            delegate: Label {
                                required property string modelData

                                textFormat: Text.PlainText
                                width: 130
                                topPadding: Theme.spacingS
                                bottomPadding: Theme.spacingS
                                text: modelData
                                font: Theme.fontUiStrong
                                color: Theme.textMuted
                                elide: Text.ElideRight
                            }
                        }
                    }

                    delegate: Row {
                        id: record

                        required property string time
                        required property var values

                        spacing: Theme.spacingM
                        leftPadding: Theme.spacingM

                        Label {
                            textFormat: Text.PlainText
                            width: 150
                            text: record.time
                            font: Theme.fontMonoSmall
                            color: Theme.text
                        }

                        Repeater {
                            model: record.values

                            delegate: Label {
                                required property string modelData

                                textFormat: Text.PlainText
                                width: 130
                                text: modelData
                                font: Theme.fontMonoSmall
                                color: Theme.text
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

    FileDialog {
        id: exportDialog

        title: qsTr("Export the history")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("CSV files (*.csv)")]
        onAccepted: tool.history.exportCsv(exportDialog.selectedFile)
    }
}
