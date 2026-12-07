// Settings → STICKER (plan/features/0042-sticker-nfc-gui-core.md, goal 3 as amended 2026-12-01;
// plan 0068 phase C): the database of saved STICKERs - how many are saved, how many with a key and
// where the keys are protected (the full section with Open, export and retention is plan 0068
// phase D), the one-time notice of the key-file import, the template folder. No "Advanced tools"
// toggle: the STICKER debug tools of plan 0043 are shown in Expert mode (ADR-0455). Keys never
// appear here.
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

    objectName: "stickerSection"
    spacing: Theme.spacingM

    Component.onCompleted: section.stickers.refresh()

    SettingsRow {
        Layout.fillWidth: true
        label: qsTr("Saved STICKERs")
        description: qsTr("Monitor keeps the STICKERs it has read and their keys in its own database.")

        Label {
            textFormat: Text.PlainText
            objectName: "stickerDatabaseStatus"
            Layout.fillWidth: true
            text: section.stickers.statusText
            color: section.stickers.error.valid ? Theme.error : Theme.text
            wrapMode: Text.Wrap
        }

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
