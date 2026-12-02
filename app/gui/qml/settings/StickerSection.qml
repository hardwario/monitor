// Settings → STICKER (plan/features/0042-sticker-nfc-gui-core.md, goal 3 as amended 2026-12-01):
// the key file (path, status "N devices", warnings). No "Advanced tools" toggle: the STICKER debug
// tools of plan 0043 are shown in Expert mode (ADR-0455). Keys never appear here.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

ColumnLayout {
    id: section

    readonly property StickerKeyFile keys: AppViewModel.stickerKeys
    readonly property StickerTemplatesViewModel templates: AppViewModel.globalPageViewModel("sticker-templates") as StickerTemplatesViewModel

    objectName: "stickerSection"
    spacing: Theme.spacingM

    SettingsRow {
        Layout.fillWidth: true
        label: qsTr("Key file")
        description: qsTr("The CSV file with the secret keys of your STICKERs (as exported by the HARDWARIO Manager app).")

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            TextField {
                objectName: "stickerKeysPath"
                Layout.fillWidth: true
                readOnly: true
                font: Theme.fontMonoSmall
                text: section.keys.path
                placeholderText: qsTr("No key file chosen")
                Accessible.name: qsTr("Key file path")
            }

            HButton {
                objectName: "stickerKeysBrowse"
                text: qsTr("Browse…")
                onClicked: keysDialog.open()
            }

            HButton {
                objectName: "stickerKeysClear"
                kind: "ghost"
                visible: section.keys.path !== ""
                text: qsTr("Clear")
                onClicked: section.keys.clear()
            }
        }

        Label {
            textFormat: Text.PlainText
            objectName: "stickerKeysStatus"
            Layout.fillWidth: true
            text: section.keys.statusText
            font: Theme.fontUiSmall
            color: section.keys.error.valid ? Theme.error : Theme.textMuted
            wrapMode: Text.Wrap
        }

        Label {
            textFormat: Text.PlainText
            objectName: "stickerKeysWarnings"
            Layout.fillWidth: true
            visible: section.keys.warningCount > 0
            text: qsTr("Lines of the file that were not used: %1").arg(section.keys.warningCount)
                  + "\n" + section.keys.warnings.join("\n")
            font: Theme.fontUiSmall
            color: Theme.warning
            wrapMode: Text.Wrap
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            HButton {
                objectName: "stickerKeysReload"
                kind: "ghost"
                visible: section.keys.path !== ""
                text: qsTr("Load again")
                onClicked: section.keys.reload()
            }

            HButton {
                objectName: "stickerKeysHelp"
                kind: "ghost"
                text: qsTr("About the key file ↗")
                onClicked: Qt.openUrlExternally(AppViewModel.docsLink("sticker-nfc-key-file"))
            }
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

    FileDialog {
        id: keysDialog

        title: qsTr("Choose the STICKER key file")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Key files (*.csv)"), qsTr("All files (*)")]
        onAccepted: section.keys.setFile(keysDialog.selectedFile)
    }
}
