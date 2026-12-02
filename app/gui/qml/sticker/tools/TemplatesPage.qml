// The global page "STICKER templates" (plan/features/0043-sticker-nfc-gui-tools.md step 2;
// ADR-0457 points 4 and 5; ADR-0350): a row like Settings, reachable without a device. The folder
// (setting sticker/templatesDir), "New template" (name; from a STICKER tab's STICKER, from its
// Configuration form, empty, or from a hex string — inline fields validated as typed), Import, and
// the list: each template with its sections, the migration notice of an older one, Edit (the
// editor replaces the list), Rename (inline in the row), Export (file), Copy hex and Delete
// (ConfirmDialog). Native file dialogs only; no other dialog. Gets `vm` from Main.qml.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: page

    property StickerTemplatesViewModel vm
    property StickerTemplatesViewModel model: null
    property string renaming: ""      // the template renamed inline
    property string pendingDelete: "" // waiting for the confirmation
    property string pendingExport: ""
    property errorInfo noError
    property url pendingImport
    // Tests.
    readonly property alias deleteDialog: deleteDialog
    readonly property alias replaceDialog: replaceDialog

    Connections {
        target: page.model

        function onReplaceConfirmationNeeded(url: url, name: string) {
            page.pendingImport = url;
            replaceDialog.title = qsTr("Replace the template “%1”?").arg(name);
            replaceDialog.open();
        }
    }

    Binding on model {
        value: page.vm
        when: page.vm !== null
        restoreMode: Binding.RestoreNone
    }

    objectName: "stickerTemplatesPage"

    TemplateEditor {
        anchors.fill: parent
        visible: page.model !== null && page.model.editing
        templates: page.model
    }

    ScrollView {
        id: scroll

        anchors.fill: parent
        visible: page.model !== null && !page.model.editing
        contentWidth: availableWidth

        ColumnLayout {
            x: Theme.spacingXl
            width: Math.min(900, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingS
            }

            Label {
                textFormat: Text.PlainText
                text: qsTr("STICKER templates")
                font: Theme.fontTitle
                color: Theme.text
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("A template is a part of a STICKER configuration (LoRaWAN basics, intervals, sensors, history, alarms; never keys) to apply to other STICKERs. The files are compatible with the HARDWARIO Manager app.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
            }

            // The folder.
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingS

                Label {
                    textFormat: Text.PlainText
                    text: qsTr("Folder")
                    color: Theme.textMuted
                }

                TextField {
                    objectName: "templatesFolder"
                    Layout.fillWidth: true
                    readOnly: true
                    font: Theme.fontMonoSmall
                    text: page.model ? page.model.directory : ""
                    Accessible.name: qsTr("Template folder")
                }

                HButton {
                    objectName: "templatesFolderBrowse"
                    text: qsTr("Change…")
                    onClicked: folderDialog.open()
                }

                HButton {
                    objectName: "templatesFolderDefault"
                    kind: "ghost"
                    text: qsTr("Default")
                    onClicked: page.model.setDirectory("")
                }

                HButton {
                    objectName: "templatesImport"
                    text: qsTr("Import…")
                    enabled: page.model !== null && !page.model.full
                    onClicked: importDialog.open()
                }
            }

            Label {
                objectName: "templatesStatus"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: text !== ""
                text: page.model ? page.model.statusText : ""
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
            }

            ErrorPanel {
                objectName: "templatesError"
                Layout.fillWidth: true
                visible: page.model !== null && page.model.error.valid
                error: page.model ? page.model.error : page.noError
                compact: true
                tabIndex: -1
            }

            // A new template.
            FlashCard {
                objectName: "templatesNew"
                Layout.fillWidth: true
                title: qsTr("New template")

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 110
                        text: qsTr("Name")
                        color: Theme.textMuted
                    }

                    TextField {
                        id: newName

                        objectName: "templateNewName"
                        Layout.fillWidth: true
                        maximumLength: 100
                        placeholderText: qsTr("e.g. Office, 15 min")
                        Accessible.name: qsTr("Name of the new template")
                    }
                }

                Label {
                    objectName: "templateNewNameError"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    readonly property string error: page.model && newName.text !== "" ? page.model.nameError(newName.text) : ""
                    visible: error !== ""
                    text: error
                    font: Theme.fontUiSmall
                    color: Theme.error
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 110
                        text: qsTr("STICKER")
                        color: Theme.textMuted
                    }

                    ComboBox {
                        id: sourceBox

                        objectName: "templateSource"
                        Layout.fillWidth: true
                        enabled: page.model !== null && page.model.sources.length > 0
                        model: page.model ? page.model.sources : []
                        textRole: "title"
                        valueRole: "index"
                        displayText: page.model !== null && page.model.sources.length === 0
                                     ? qsTr("No STICKER tab open") : currentText
                        currentIndex: page.model ? sourceBox.indexOfValue(page.model.source) : -1
                        Accessible.name: qsTr("STICKER to take the configuration from")
                        onActivated: page.model.source = sourceBox.currentValue
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    readonly property bool named: page.model !== null && page.model.nameError(newName.text) === ""
                    readonly property var source: page.model !== null && sourceBox.currentIndex >= 0
                                                  ? page.model.sources[sourceBox.currentIndex] : null

                    HButton {
                        objectName: "templateFromDevice"
                        enabled: parent.named && parent.source !== null && parent.source.canRead && !page.model.reading
                        text: qsTr("From the STICKER")
                        toolTipText: qsTr("Reads the configuration of the STICKER")
                        onClicked: if (page.model.newFromDevice(newName.text)) newName.clear()
                    }

                    HButton {
                        objectName: "templateFromForm"
                        enabled: parent.named && parent.source !== null && parent.source.hasForm
                        text: qsTr("From its configuration form")
                        toolTipText: qsTr("Takes the values of the STICKER's Configuration page, also those not saved yet")
                        onClicked: if (page.model.newFromForm(newName.text)) newName.clear()
                    }

                    HButton {
                        objectName: "templateEmpty"
                        enabled: parent.named
                        text: qsTr("Empty")
                        onClicked: if (page.model.newEmpty(newName.text)) newName.clear()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 110
                        text: qsTr("Hex string")
                        color: Theme.textMuted
                    }

                    TextField {
                        id: hexField

                        objectName: "templateHex"
                        Layout.fillWidth: true
                        font: Theme.fontMonoSmall
                        maximumLength: 8192
                        placeholderText: qsTr("Paste a template shared from the Manager app")
                        Accessible.name: qsTr("Template hex string")
                    }

                    HButton {
                        objectName: "templateFromHex"
                        enabled: page.model !== null && page.model.nameError(newName.text) === ""
                                 && page.model.hexError(hexField.text) === ""
                        text: qsTr("Add from hex")
                        onClicked: {
                            if (page.model.newFromHex(newName.text, hexField.text)) {
                                newName.clear();
                                hexField.clear();
                            }
                        }
                    }
                }

                Label {
                    objectName: "templateHexError"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    readonly property string error: page.model && hexField.text !== "" ? page.model.hexError(hexField.text) : ""
                    visible: error !== ""
                    text: error
                    font: Theme.fontUiSmall
                    color: Theme.error
                }
            }

            WarningBanner {
                Layout.fillWidth: true
                visible: page.model !== null && page.model.skippedCount > 0
                text: page.model ? qsTr("Files in the folder that are not templates: %1").arg(page.model.skippedCount) : ""
            }

            EmptyState {
                Layout.fillWidth: true
                visible: page.model !== null && page.model.templates.count === 0
                headline: qsTr("No templates yet")
                text: qsTr("Create one above, or import a template file.")
            }

            Repeater {
                model: page.model ? page.model.templates : null

                delegate: FlashCard {
                    id: row

                    required property string name
                    required property int settings
                    required property string sections
                    required property string created
                    required property string source
                    required property var migration
                    readonly property bool renamingThis: page.renaming === row.name

                    objectName: "templateRow_" + row.name
                    Layout.fillWidth: true

                    RowLayout {
                        Layout.fillWidth: true
                        visible: !row.renamingThis
                        spacing: Theme.spacingM

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: row.name
                                font: Theme.fontUiStrong
                                color: Theme.text
                                elide: Text.ElideRight
                            }

                            Label {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: qsTr("%1 · settings: %2").arg(row.sections).arg(row.settings)
                                      + (row.source !== "" ? " · " + qsTr("from STICKER %1").arg(row.source) : "")
                                color: Theme.textMuted
                                wrapMode: Text.Wrap
                            }
                        }

                        HButton {
                            objectName: "templateEdit_" + row.name
                            text: qsTr("Edit")
                            onClicked: page.model.edit(row.name)
                        }

                        HButton {
                            objectName: "templateRename_" + row.name
                            kind: "ghost"
                            text: qsTr("Rename")
                            onClicked: {
                                page.renaming = row.name;
                                renameField.text = row.name;
                                renameField.forceActiveFocus();
                            }
                        }

                        HButton {
                            objectName: "templateExport_" + row.name
                            kind: "ghost"
                            text: qsTr("Export…")
                            onClicked: {
                                page.pendingExport = row.name;
                                exportDialog.selectedFile = exportDialog.currentFolder + "/" + page.model.exportFileName(row.name);
                                exportDialog.open();
                            }
                        }

                        HButton {
                            objectName: "templateCopyHex_" + row.name
                            kind: "ghost"
                            text: qsTr("Copy hex")
                            onClicked: page.model.copyHex(row.name)
                        }

                        HButton {
                            objectName: "templateDelete_" + row.name
                            kind: "danger"
                            text: qsTr("Delete")
                            onClicked: {
                                page.pendingDelete = row.name;
                                deleteDialog.title = qsTr("Delete the template “%1”?").arg(row.name);
                                deleteDialog.open();
                            }
                        }
                    }

                    // Rename inline (ADR-0457 point 4).
                    RowLayout {
                        Layout.fillWidth: true
                        visible: row.renamingThis
                        spacing: Theme.spacingS

                        TextField {
                            id: renameField

                            objectName: "templateRenameField_" + row.name
                            Layout.fillWidth: true
                            maximumLength: 100
                            Accessible.name: qsTr("New name of %1").arg(row.name)
                            onAccepted: if (renameSave.enabled) renameSave.clicked()
                            Keys.onEscapePressed: page.renaming = ""
                        }

                        HButton {
                            id: renameSave

                            objectName: "templateRenameSave_" + row.name
                            kind: "primary"
                            enabled: page.model !== null && page.model.nameError(renameField.text, row.name) === ""
                            text: qsTr("Rename")
                            onClicked: {
                                if (page.model.rename(row.name, renameField.text))
                                    page.renaming = "";
                            }
                        }

                        HButton {
                            objectName: "templateRenameCancel_" + row.name
                            kind: "ghost"
                            text: qsTr("Cancel")
                            onClicked: page.renaming = ""
                        }
                    }

                    Label {
                        objectName: "templateRenameError_" + row.name
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        readonly property string error: row.renamingThis && page.model ? page.model.nameError(renameField.text, row.name) : ""
                        visible: error !== ""
                        text: error
                        font: Theme.fontUiSmall
                        color: Theme.error
                    }

                    // ADR-0350: what the migration of an older template changed.
                    WarningBanner {
                        objectName: "templateMigration_" + row.name
                        Layout.fillWidth: true
                        visible: row.migration.length > 0
                        text: qsTr("Converted from older firmware:") + "\n" + row.migration.join("\n")
                        actionText: qsTr("Got it")
                        onActionTriggered: page.model.dismissNotes(row.name)
                    }
                }
            }

            Item {
                implicitHeight: Theme.spacingS
            }
        }
    }

    ConfirmDialog {
        id: deleteDialog

        objectName: "templateDeleteDialog"
        consequence: qsTr("The template file is deleted from the folder.")
        acceptText: qsTr("Delete")
        destructive: true
        onAccepted: {
            if (page.model && page.pendingDelete !== "")
                page.model.remove(page.pendingDelete);
            page.pendingDelete = "";
        }
        onRejected: page.pendingDelete = ""
    }

    ConfirmDialog {
        id: replaceDialog

        objectName: "templateReplaceDialog"
        consequence: qsTr("A template of this name is in the folder already; importing replaces it.")
        acceptText: qsTr("Replace")
        rejectText: qsTr("Cancel")
        destructive: true
        onAccepted: page.model.importFile(page.pendingImport, true)
    }

    FileDialog {
        id: importDialog

        title: qsTr("Import a template")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Template files (*.json)"), qsTr("All files (*)")]
        onAccepted: page.model.importFile(importDialog.selectedFile)
    }

    FileDialog {
        id: exportDialog

        title: qsTr("Export the template")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Template files (*.json)")]
        onAccepted: {
            page.model.exportFile(page.pendingExport, exportDialog.selectedFile);
            page.pendingExport = "";
        }
    }

    FolderDialog {
        id: folderDialog

        title: qsTr("Choose the template folder")
        onAccepted: page.model.setDirectory(folderDialog.selectedFolder)
    }
}
