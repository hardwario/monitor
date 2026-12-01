// The unknown-device view of a STICKER tab (plan/features/0042-sticker-nfc-gui-core.md, goal 4): the
// STICKER's serial is not in the key file. A view of the tab's page area (plan 0052, ADR-0387), not
// a dialog: what happened, [Choose key file…] (Settings → STICKER holds the same file) and what can
// be read without a key - the basic info and the claim info (plain channel).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: view

    required property StickerTabViewModel sticker

    objectName: "unknownSticker"

    ScrollView {
        id: scroll

        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            x: Math.max(Theme.spacingXl, (scroll.availableWidth - width) / 2)
            width: Math.min(820, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingS
            }

            Label {
                textFormat: Text.PlainText
                objectName: "unknownStickerTitle"
                Layout.fillWidth: true
                text: qsTr("STICKER %1 is not in the key file").arg(view.sticker.serialText)
                font: Theme.fontTitle
                color: Theme.text
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Its configuration and commands need its secret key. Choose the key file that contains this STICKER (a CSV file with the columns serial, name, secret_key, vendor_key and tags).")
                color: Theme.text
                wrapMode: Text.Wrap
            }

            Label {
                textFormat: Text.PlainText
                objectName: "unknownKeyFileStatus"
                Layout.fillWidth: true
                text: AppViewModel.stickerKeys.path !== ""
                      ? qsTr("Key file: %1 — %2").arg(AppViewModel.stickerKeys.path).arg(AppViewModel.stickerKeys.statusText)
                      : AppViewModel.stickerKeys.statusText
                color: AppViewModel.stickerKeys.error.valid ? Theme.error : Theme.textMuted
                wrapMode: Text.WrapAnywhere
            }

            Flow {
                Layout.fillWidth: true
                spacing: Theme.spacingS

                HButton {
                    objectName: "chooseKeyFile"
                    kind: "primary"
                    text: qsTr("Choose key file…")
                    onClicked: keyFileDialog.open()
                }

                HButton {
                    objectName: "unknownKeyFileHelp"
                    kind: "ghost"
                    text: qsTr("About the key file ↗")
                    onClicked: Qt.openUrlExternally(AppViewModel.docsLink("sticker-nfc-key-file"))
                }
            }

            FlashCard {
                objectName: "unknownBasicInfo"
                Layout.fillWidth: true
                title: qsTr("Without a key")

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.spacingL
                    rowSpacing: Theme.spacingXs

                    Label {
                        text: qsTr("Serial number")
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: view.sticker.serialText
                        color: Theme.text
                    }

                    Label {
                        text: qsTr("Firmware")
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: view.sticker.firmware
                        color: Theme.text
                    }

                    Label {
                        text: qsTr("Configuration version")
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: view.sticker.configVersion
                        color: Theme.text
                    }

                    Label {
                        text: qsTr("Claim")
                        color: Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        objectName: "unknownClaim"
                        Layout.fillWidth: true
                        text: !view.sticker.claimInfo.available ? qsTr("Not read")
                              : view.sticker.claimInfo.claimed ? qsTr("Claimed")
                              : qsTr("Not claimed yet (claim token %1)").arg(view.sticker.claimInfo.token)
                        color: Theme.text
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }

            Item {
                implicitHeight: Theme.spacingS
            }
        }
    }

    FileDialog {
        id: keyFileDialog

        title: qsTr("Choose the STICKER key file")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Key files (*.csv)"), qsTr("All files (*)")]
        onAccepted: view.sticker.chooseKeyFile(keyFileDialog.selectedFile)
    }
}
