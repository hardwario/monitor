// The unknown-device view of a STICKER tab (plan/features/0042-sticker-nfc-gui-core.md, goal 4):
// no key of the STICKER is saved in Monitor's database (plan 0068), or the saved keys cannot be
// read (the error). A view of the tab's page area (plan 0052, ADR-0387), not a dialog: what
// happened, how a key gets in (plan 0068 D2: "Add its key…" opens the Add form of the global page
// "Saved STICKERs" with the serial filled in; "Import…" its import) and what can be read without a
// key - the basic info and the claim info (plain channel).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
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
                text: qsTr("No key of STICKER %1 is saved").arg(view.sticker.serialText)
                font: Theme.fontTitle
                color: Theme.text
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Its configuration and commands need its secret key. Add its key in Saved STICKERs, or import a key file that contains this STICKER, then read the STICKER again.")
                color: Theme.text
                wrapMode: Text.Wrap
            }

            Label {
                textFormat: Text.PlainText
                objectName: "unknownKeyFileStatus"
                Layout.fillWidth: true
                visible: text !== ""
                text: view.sticker.error.valid ? view.sticker.error.message : ""
                color: Theme.error
                wrapMode: Text.Wrap
            }

            Flow {
                Layout.fillWidth: true
                spacing: Theme.spacingS

                HButton {
                    objectName: "unknownAddKey"
                    kind: "primary"
                    text: qsTr("Add its key…")
                    enabled: view.sticker.serialText !== ""
                    onClicked: {
                        const saved = AppViewModel.globalPageViewModel("sticker-saved") as SavedStickersViewModel;
                        AppViewModel.openGlobalPage("sticker-saved");
                        saved.showAdd(view.sticker.serialText);
                    }
                }

                HButton {
                    objectName: "unknownReadAgain"
                    text: qsTr("Read again")
                    enabled: view.sticker.canReadAgain
                    onClicked: view.sticker.readAgain()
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
}
