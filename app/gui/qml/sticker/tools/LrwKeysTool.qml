// "LoRaWAN keys", a tool of the STICKER Tools page (plan/features/0043-sticker-nfc-gui-tools.md
// step 7): "Read keys" adds the STICKER on the reader to the session list (≤ 100); each key is
// masked until shown per field; Export (JSON / CSV / text, native file dialog), Copy and
// "Clear list". Everything comes from StickerLrwKeysViewModel; the keys never leave it masked.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: tool

    property StickerLrwKeysViewModel keys: null
    property errorInfo noError

    objectName: "lrwKeysTool"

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
                    objectName: "lrwRead"
                    kind: "primary"
                    text: qsTr("Read keys")
                    enabled: tool.keys !== null && tool.keys.canRead
                    onClicked: tool.keys.read()
                }

                Label {
                    objectName: "lrwStatus"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: tool.keys ? tool.keys.statusText : ""
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }

                HButton {
                    objectName: "lrwCopy"
                    kind: "ghost"
                    enabled: tool.keys !== null && tool.keys.count > 0
                    text: qsTr("Copy")
                    onClicked: tool.keys.copyAll()
                }

                HButton {
                    objectName: "lrwExport"
                    enabled: tool.keys !== null && tool.keys.count > 0
                    text: qsTr("Export…")
                    onClicked: {
                        exportDialog.selectedFile = exportDialog.currentFolder + "/" + tool.keys.exportFileName;
                        exportDialog.open();
                    }
                }

                HButton {
                    objectName: "lrwClear"
                    kind: "ghost"
                    enabled: tool.keys !== null && tool.keys.count > 0
                    text: qsTr("Clear list")
                    onClicked: tool.keys.clearList()
                }
            }

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("The keys give access to the STICKERs' LoRaWAN traffic: export or copy them only to hand them to your network server.")
                font: Theme.fontUiSmall
                color: Theme.warning
                wrapMode: Text.Wrap
            }

            ErrorPanel {
                Layout.fillWidth: true
                visible: tool.keys !== null && tool.keys.error.valid
                error: tool.keys ? tool.keys.error : tool.noError
                compact: true
                tabIndex: -1
            }

            EmptyState {
                Layout.fillWidth: true
                visible: tool.keys !== null && tool.keys.count === 0
                headline: qsTr("No keys read yet")
                text: qsTr("Place a STICKER on the reader and read its keys; read several to collect them in the list.")
            }

            Repeater {
                model: tool.keys ? tool.keys.devices : []

                delegate: FlashCard {
                    id: device

                    required property var modelData

                    objectName: "lrwDevice_" + device.modelData.serial
                    Layout.fillWidth: true
                    title: device.modelData.name !== "" ? qsTr("%1 · %2").arg(device.modelData.name).arg(device.modelData.serial)
                                                        : device.modelData.serial

                    Repeater {
                        model: device.modelData.fields

                        delegate: RowLayout {
                            id: field

                            required property var modelData

                            Layout.fillWidth: true
                            spacing: Theme.spacingM

                            Label {
                                textFormat: Text.PlainText
                                Layout.preferredWidth: 180
                                text: field.modelData.label
                                color: Theme.textMuted
                            }

                            Label {
                                objectName: "lrwValue_" + device.modelData.serial + "_" + field.modelData.key
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: field.modelData.value
                                font: Theme.fontMono
                                color: Theme.text
                                elide: Text.ElideRight
                            }

                            HButton {
                                objectName: "lrwReveal_" + device.modelData.serial + "_" + field.modelData.key
                                kind: "ghost"
                                visible: field.modelData.secret
                                text: field.modelData.revealed ? qsTr("Hide") : qsTr("Show")
                                onClicked: tool.keys.reveal(device.modelData.serial, field.modelData.key, !field.modelData.revealed)
                            }
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: exportDialog

        title: qsTr("Export the LoRaWAN keys")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("JSON files (*.json)"), qsTr("CSV files (*.csv)"), qsTr("Text files (*.txt)")]
        onAccepted: tool.keys.exportFile(exportDialog.selectedFile)
    }
}
