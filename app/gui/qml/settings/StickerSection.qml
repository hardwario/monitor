// Settings → STICKER (plan/features/0042-sticker-nfc-gui-core.md, goal 3 as amended 2026-12-01;
// plan 0068 phases C and D): the database of saved STICKERs - how many are saved, how many with a
// key, Open (the global page "Saved STICKERs"), where the keys are protected ("Protect with the
// system keychain" while they are in the key file), the last export with keys and how many keys
// changed since (D12, Export…), the change-log retention, the batch result sound (ADR-0469), the
// one-time notice of the key-file import, the template folder. No "Advanced tools" toggle: the
// STICKER debug tools of plan 0043 are shown in Expert mode (ADR-0455). Keys never appear here.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

ColumnLayout {
    id: section

    readonly property StickerDatabaseService stickers: AppViewModel.stickers
    readonly property StickerTemplatesViewModel templates: AppViewModel.globalPageViewModel("sticker-templates") as StickerTemplatesViewModel
    readonly property SavedStickersViewModel saved: AppViewModel.globalPageViewModel("sticker-saved") as SavedStickersViewModel

    objectName: "stickerSection"
    spacing: Theme.spacingM

    Component.onCompleted: section.stickers.refresh()

    SettingsRow {
        Layout.fillWidth: true
        label: qsTr("Saved STICKERs")
        description: qsTr("Monitor keeps the STICKERs it has read and their keys in its own database.")

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            Label {
                textFormat: Text.PlainText
                objectName: "stickerDatabaseStatus"
                Layout.fillWidth: true
                text: section.stickers.statusText
                color: section.stickers.error.valid ? Theme.error : Theme.text
                wrapMode: Text.Wrap
            }

            HButton {
                objectName: "stickerDatabaseOpen"
                text: qsTr("Open")
                onClicked: AppViewModel.openGlobalPage("sticker-saved")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            Label {
                textFormat: Text.PlainText
                objectName: "stickerKeyProtection"
                Layout.fillWidth: true
                visible: text !== ""
                text: section.stickers.protectionText
                font: Theme.fontUiSmall
                color: section.stickers.lessProtected ? Theme.warning : Theme.textMuted
                wrapMode: Text.Wrap
            }

            HButton {
                objectName: "stickerProtectWithKeychain"
                visible: section.stickers.canProtectWithKeychain
                text: qsTr("Protect with the system keychain")
                onClicked: section.stickers.protectWithKeychain()
            }
        }

        // D12: the reminder to export the keys.
        RowLayout {
            Layout.fillWidth: true
            visible: section.stickers.lastExportText !== ""
            spacing: Theme.spacingS

            Label {
                textFormat: Text.PlainText
                objectName: "stickerLastExport"
                Layout.fillWidth: true
                text: section.stickers.lastExportText
                font: Theme.fontUiSmall
                color: section.stickers.exportReminder ? Theme.warning : Theme.textMuted
                wrapMode: Text.Wrap
            }

            HButton {
                objectName: "stickerExportKeys"
                text: qsTr("Export…")
                enabled: section.saved !== null
                onClicked: {
                    AppViewModel.openGlobalPage("sticker-saved");
                    section.saved.showExportWithKeys();
                }
            }
        }

        Label {
            textFormat: Text.PlainText
            objectName: "stickerImportNotice"
            Layout.fillWidth: true
            visible: text !== ""
            text: section.stickers.notice
            font: Theme.fontUiSmall
            color: Theme.text
            wrapMode: Text.Wrap
        }

        HButton {
            objectName: "stickerImportNoticeDismiss"
            kind: "ghost"
            visible: section.stickers.notice !== ""
            text: qsTr("Dismiss")
            onClicked: section.stickers.dismissNotice()
        }
    }

    // ADR-0466: how long the change log of a saved STICKER keeps its entries (200 at most always).
    SettingsRow {
        Layout.fillWidth: true
        label: qsTr("Change log")
        description: qsTr("How long the change log of each saved STICKER keeps its entries (200 entries at most).")

        ComboBox {
            id: retentionBox

            objectName: "stickerLogRetention"
            Layout.preferredWidth: 220
            textRole: "text"
            valueRole: "days"
            model: [
                { days: 0, text: qsTr("Off (no age limit)") },
                { days: 30, text: qsTr("30 days") },
                { days: 60, text: qsTr("60 days") },
                { days: 90, text: qsTr("90 days") }
            ]
            currentIndex: [0, 30, 60, 90].indexOf(section.stickers.retentionDays)
            Accessible.name: qsTr("Change log")
            onActivated: section.stickers.retentionDays = retentionBox.currentValue
        }
    }

    // ADR-0469: a short sound per STICKER of a batch.
    SettingsRow {
        Layout.fillWidth: true
        label: qsTr("Batch sound")
        description: qsTr("A short sound for each STICKER of a batch change: one when it is done, another when it failed.")

        Switch {
            objectName: "stickerBatchSound"
            text: qsTr("Play the result sound")
            checked: section.stickers.batchSound
            onToggled: section.stickers.batchSound = checked
        }
    }

    // Plan 0043 (ADR-0350, ADR-0455): the folder of the STICKER templates (sticker/templatesDir).
    SettingsRow {
        Layout.fillWidth: true
        label: qsTr("Template folder")
        description: qsTr("Where the STICKER configuration templates are kept (one file each).")

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            TextField {
                objectName: "stickerTemplatesPath"
                Layout.fillWidth: true
                readOnly: true
                font: Theme.fontMonoSmall
                text: section.templates ? section.templates.directory : ""
                Accessible.name: qsTr("Template folder")
            }

            HButton {
                objectName: "stickerTemplatesBrowse"
                text: qsTr("Browse…")
                enabled: section.templates !== null
                onClicked: templatesDialog.open()
            }

            HButton {
                objectName: "stickerTemplatesDefault"
                kind: "ghost"
                enabled: section.templates !== null
                text: qsTr("Default")
                onClicked: section.templates.setDirectory("")
            }
        }
    }

    FolderDialog {
        id: templatesDialog

        title: qsTr("Choose the template folder")
        onAccepted: section.templates.setDirectory(templatesDialog.selectedFolder)
    }
}
