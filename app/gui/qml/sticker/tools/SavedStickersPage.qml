// The global page "Saved STICKERs" (plan/features/0068 phase D, steps D1 and D2; ADR-0457,
// ADR-0463, ADR-0467): a row like Settings, reachable without a device. The table of the database
// of saved STICKERs (search, sort by column, ticks for the selection; a virtualised ListView for
// up to 100 000 rows), the details of the current row (rename, tags, change log) and the views
// Add… (inline fields; the keys are write-only and cleared after the save), Import… (the review
// with one key choice for the whole import) and Export… (with / without keys). Delete… and
// replacing a saved key ask with ConfirmDialog; files through the native file dialogs. No other
// dialog. Gets `vm` from Main.qml. Keys are never shown: only the Add form's own fields hold what
// the user types.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: page

    property SavedStickersViewModel vm
    property SavedStickersViewModel model: null
    property errorInfo noError
    readonly property bool listShown: page.model !== null && page.model.view === "list"
    // Tests.
    readonly property alias deleteDialog: deleteDialog
    readonly property alias replaceDialog: replaceDialog
    readonly property alias addSecretKey: addSecretKey
    readonly property alias addVendorKey: addVendorKey

    function clearAddForm() {
        // The keys first (write-only).
        addSecretKey.clear();
        addVendorKey.clear();
        addSerial.clear();
        addName.clear();
        addTags.clear();
    }

    function saveAdd(replace: bool) {
        page.model.add(addSerial.text, addName.text, addTags.text, addSecretKey.text, addVendorKey.text, replace);
    }

    objectName: "savedStickersPage"

    Binding on model {
        value: page.vm
        when: page.vm !== null
        restoreMode: Binding.RestoreNone
    }

    onModelChanged: if (page.model) page.model.refresh()

    Connections {
        target: page.model

        function onAdded() {
            page.clearAddForm();
        }

        function onReplaceKeyConfirmationNeeded(title: string) {
            replaceDialog.title = title;
            replaceDialog.open();
        }

        function onAddFormOpened(serial: string) {
            page.clearAddForm();
            addSerial.text = serial;
            (serial === "" ? addSerial : addSecretKey).forceActiveFocus();
        }
    }

    ColumnLayout {
        id: content

        anchors.fill: parent
        anchors.leftMargin: Theme.spacingXl
        anchors.rightMargin: Theme.spacingXl
        anchors.topMargin: Theme.spacingM
        anchors.bottomMargin: Theme.spacingM
        spacing: Theme.spacingS

        Label {
            textFormat: Text.PlainText
            text: qsTr("Saved STICKERs")
            font: Theme.fontTitle
            color: Theme.text
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }

        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: page.listShown
            text: qsTr("The STICKERs Monitor has read or you added, with their keys. Keys are never shown; export them to keep a copy.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
        }

        // The toolbar of the list.
        Flow {
            Layout.fillWidth: true
            visible: page.listShown
            spacing: Theme.spacingS

            TextField {
                id: searchField

                objectName: "savedSearch"
                width: 240
                placeholderText: qsTr("Search name, serial or tag")
                text: page.model ? page.model.search : ""
                maximumLength: 100
                Accessible.name: qsTr("Search saved STICKERs")
                onTextEdited: page.model.search = text
            }

            HButton {
                objectName: "savedAdd"
                kind: "primary"
                text: qsTr("Add…")
                enabled: page.model !== null && !page.model.busy
                onClicked: page.model.showAdd("")
            }

            HButton {
                objectName: "savedImport"
                text: qsTr("Import…")
                enabled: page.model !== null && !page.model.busy
                onClicked: importDialog.open()
            }

            HButton {
                objectName: "savedExport"
                text: qsTr("Export…")
                enabled: page.model !== null && !page.model.busy && page.model.stickers.count > 0
                onClicked: page.model.showExport()
            }

            HButton {
                objectName: "savedDelete"
                kind: "danger"
                text: qsTr("Delete…")
                enabled: page.model !== null && !page.model.busy && page.model.selectedCount > 0
                onClicked: {
                    deleteDialog.title = page.model.deleteTitle();
                    deleteDialog.open();
                }
            }
        }

        Label {
            objectName: "savedStatus"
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
            objectName: "savedError"
            Layout.fillWidth: true
            visible: page.model !== null && page.model.error.valid
            error: page.model ? page.model.error : page.noError
            compact: true
            tabIndex: -1
        }

        // ---- the table ---------------------------------------------------------------------
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.listShown
            spacing: 0

            RowLayout {
                id: header

                objectName: "savedHeader"
                Layout.fillWidth: true
                spacing: Theme.spacingS

                Item {
                    Layout.preferredWidth: 32
                }

                Repeater {
                    model: [
                        { column: SavedStickersViewModel.NameColumn, title: qsTr("Name"), width: -1 },
                        { column: SavedStickersViewModel.SerialColumn, title: qsTr("Serial number"), width: 110 },
                        { column: SavedStickersViewModel.TagsColumn, title: qsTr("Tags"), width: -1 },
                        { column: SavedStickersViewModel.FirmwareColumn, title: qsTr("Firmware"), width: 80 },
                        { column: SavedStickersViewModel.LastSeenColumn, title: qsTr("Last seen"), width: 130 },
                        { column: SavedStickersViewModel.KeyStateColumn, title: qsTr("Key"), width: 150 }
                    ]

                    delegate: ItemDelegate {
                        id: headerCell

                        required property var modelData
                        readonly property bool sorted: page.model !== null && page.model.sortColumn === headerCell.modelData.column

                        objectName: "savedSort_" + headerCell.modelData.column
                        Layout.fillWidth: headerCell.modelData.width < 0
                        Layout.preferredWidth: headerCell.modelData.width < 0 ? 100 : headerCell.modelData.width
                        padding: Theme.spacingXs
                        text: headerCell.modelData.title + (headerCell.sorted ? (page.model.sortAscending ? " ▲" : " ▼") : "")
                        font: Theme.fontUiStrong
                        Accessible.name: qsTr("Sort by %1").arg(headerCell.modelData.title)
                        onClicked: page.model.sortBy(headerCell.modelData.column)
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.border
            }

            EmptyState {
                Layout.fillWidth: true
                visible: page.model !== null && !page.model.loading && page.model.stickers.count === 0
                headline: page.model !== null && page.model.search !== "" ? qsTr("No saved STICKER matches") : qsTr("No saved STICKERs yet")
                text: qsTr("Place a STICKER on the reader, add one, or import a key file.")
            }

            ListView {
                id: table

                objectName: "savedTable"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 120
                clip: true
                visible: page.model !== null && page.model.stickers.count > 0
                model: page.model ? page.model.stickers : null
                reuseItems: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                Accessible.role: Accessible.Table
                Accessible.name: qsTr("Saved STICKERs")

                delegate: ItemDelegate {
                    id: rowItem

                    required property string serial
                    required property string name
                    required property string tags
                    required property string firmware
                    required property string lastSeen
                    required property string keyState
                    required property string keyStateId
                    required property bool selected
                    required property bool current

                    objectName: "savedRow_" + rowItem.serial
                    width: ListView.view.width
                    padding: Theme.spacingXs
                    highlighted: rowItem.current
                    Accessible.name: qsTr("STICKER %1 %2, %3").arg(rowItem.serial).arg(rowItem.name).arg(rowItem.keyState)
                    onClicked: page.model.setCurrent(rowItem.serial)

                    contentItem: RowLayout {
                        spacing: Theme.spacingS

                        CheckBox {
                            objectName: "savedTick_" + rowItem.serial
                            Layout.preferredWidth: 32
                            padding: 0
                            checked: rowItem.selected
                            Accessible.name: qsTr("Select STICKER %1").arg(rowItem.serial)
                            onToggled: page.model.toggleSelected(rowItem.serial)
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.preferredWidth: 100
                            text: rowItem.name
                            color: Theme.text
                            elide: Text.ElideRight
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.preferredWidth: 110
                            text: rowItem.serial
                            font: Theme.fontMonoSmall
                            color: Theme.text
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.preferredWidth: 100
                            text: rowItem.tags
                            color: Theme.textMuted
                            elide: Text.ElideRight
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.preferredWidth: 80
                            text: rowItem.firmware
                            color: Theme.text
                            elide: Text.ElideRight
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.preferredWidth: 130
                            text: rowItem.lastSeen
                            color: Theme.textMuted
                            elide: Text.ElideRight
                        }

                        Label {
                            textFormat: Text.PlainText
                            Layout.preferredWidth: 150
                            text: rowItem.keyState
                            color: rowItem.keyStateId === "saved" ? Theme.text : Theme.warning
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            Label {
                objectName: "savedCount"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                topPadding: Theme.spacingXs
                text: page.model ? page.model.countText : ""
                font: Theme.fontUiSmall
                color: Theme.textMuted
            }
        }

        // ---- the current row: rename, tags, change log --------------------------------------
        FlashCard {
            id: details

            objectName: "savedDetails"
            Layout.fillWidth: true
            Layout.maximumHeight: 230
            visible: page.listShown && page.model.current !== ""
            title: page.model && page.model.current !== "" ? qsTr("STICKER %1").arg(page.model.current) : ""

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingS

                TextField {
                    id: renameField

                    objectName: "savedRenameField"
                    Layout.fillWidth: true
                    maximumLength: 100
                    placeholderText: qsTr("Name")
                    text: page.model ? page.model.currentName : ""
                    Accessible.name: qsTr("Name of the STICKER")
                    onAccepted: renameSave.clicked()
                }

                HButton {
                    id: renameSave

                    objectName: "savedRename"
                    text: qsTr("Rename")
                    enabled: page.model !== null && renameField.text !== page.model.currentName && page.model.nameError(renameField.text) === ""
                    onClicked: page.model.rename(page.model.current, renameField.text)
                }

                TextField {
                    id: tagsField

                    objectName: "savedTagsField"
                    Layout.fillWidth: true
                    maximumLength: 1100
                    placeholderText: qsTr("Tags, separated by commas")
                    text: page.model ? page.model.currentTags : ""
                    Accessible.name: qsTr("Tags of the STICKER")
                    onAccepted: tagsSave.clicked()
                }

                HButton {
                    id: tagsSave

                    objectName: "savedSetTags"
                    text: qsTr("Save tags")
                    enabled: page.model !== null && tagsField.text !== page.model.currentTags && page.model.tagsError(tagsField.text) === ""
                    onClicked: page.model.setTags(page.model.current, tagsField.text)
                }

                HButton {
                    objectName: "savedDetailsClose"
                    kind: "ghost"
                    text: qsTr("Close")
                    onClicked: page.model.setCurrent("")
                }
            }

            Label {
                textFormat: Text.PlainText
                text: qsTr("Change log")
                font: Theme.fontUiStrong
                color: Theme.text
            }

            ListView {
                objectName: "savedChangeLog"
                Layout.fillWidth: true
                Layout.preferredHeight: 110
                clip: true
                model: page.model ? page.model.changeLog : []
                ScrollBar.vertical: ScrollBar {}

                delegate: Label {
                    required property var modelData

                    width: ListView.view.width
                    textFormat: Text.PlainText
                    text: modelData.when + " · " + modelData.kind + (modelData.text !== "" ? " · " + modelData.text : "")
                    font: Theme.fontUiSmall
                    color: Theme.text
                    wrapMode: Text.Wrap
                }

                Label {
                    anchors.centerIn: parent
                    visible: parent.count === 0
                    textFormat: Text.PlainText
                    text: page.model && page.model.changeLogLoading ? qsTr("Loading…") : qsTr("No entries yet.")
                    color: Theme.textMuted
                }
            }
        }

        // ---- Add… ------------------------------------------------------------------------------
        ScrollView {
            id: addView

            objectName: "savedAddView"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.model !== null && page.model.view === "add"
            contentWidth: availableWidth

            FlashCard {
                width: Math.min(760, addView.availableWidth)
                title: qsTr("Add a STICKER")

                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("The keys are saved encrypted and never shown again; they can only be replaced. The secret key is 32 hexadecimal digits, as in a key file or the HARDWARIO Manager app.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.spacingM
                    rowSpacing: Theme.spacingXs

                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Serial number")
                        color: Theme.textMuted
                    }

                    TextField {
                        id: addSerial

                        objectName: "savedAddSerial"
                        Layout.fillWidth: true
                        maximumLength: 10
                        inputMethodHints: Qt.ImhDigitsOnly
                        Accessible.name: qsTr("Serial number")
                    }

                    Item {
                        implicitWidth: 1
                        visible: addSerialError.visible
                    }

                    Label {
                        id: addSerialError

                        objectName: "savedAddSerialError"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        readonly property string error: page.model && addSerial.text !== "" ? page.model.serialError(addSerial.text) : ""
                        visible: error !== ""
                        text: error
                        font: Theme.fontUiSmall
                        color: Theme.error
                        wrapMode: Text.Wrap
                    }

                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Name")
                        color: Theme.textMuted
                    }

                    TextField {
                        id: addName

                        objectName: "savedAddName"
                        Layout.fillWidth: true
                        maximumLength: 100
                        placeholderText: qsTr("Optional")
                        Accessible.name: qsTr("Name")
                    }

                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Tags")
                        color: Theme.textMuted
                    }

                    TextField {
                        id: addTags

                        objectName: "savedAddTags"
                        Layout.fillWidth: true
                        maximumLength: 1100
                        placeholderText: qsTr("Optional, separated by commas")
                        Accessible.name: qsTr("Tags")
                    }

                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Secret key")
                        color: Theme.textMuted
                    }

                    TextField {
                        id: addSecretKey

                        objectName: "savedAddSecretKey"
                        Layout.fillWidth: true
                        maximumLength: 80
                        font: Theme.fontMonoSmall
                        echoMode: TextInput.PasswordEchoOnEdit
                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                        Accessible.name: qsTr("Secret key")
                    }

                    Item {
                        implicitWidth: 1
                        visible: addSecretError.visible
                    }

                    Label {
                        id: addSecretError

                        objectName: "savedAddSecretKeyError"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        readonly property string error: page.model && addSecretKey.text !== "" ? page.model.keyError(addSecretKey.text, true) : ""
                        visible: error !== ""
                        text: error
                        font: Theme.fontUiSmall
                        color: Theme.error
                        wrapMode: Text.Wrap
                    }

                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Vendor key")
                        color: Theme.textMuted
                    }

                    TextField {
                        id: addVendorKey

                        objectName: "savedAddVendorKey"
                        Layout.fillWidth: true
                        maximumLength: 80
                        font: Theme.fontMonoSmall
                        placeholderText: qsTr("Optional")
                        echoMode: TextInput.PasswordEchoOnEdit
                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                        Accessible.name: qsTr("Vendor key")
                    }

                    Item {
                        implicitWidth: 1
                        visible: addVendorError.visible
                    }

                    Label {
                        id: addVendorError

                        objectName: "savedAddVendorKeyError"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        readonly property string error: page.model && addVendorKey.text !== "" ? page.model.keyError(addVendorKey.text, false) : ""
                        visible: error !== ""
                        text: error
                        font: Theme.fontUiSmall
                        color: Theme.error
                        wrapMode: Text.Wrap
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    HButton {
                        objectName: "savedAddSave"
                        kind: "primary"
                        text: qsTr("Save")
                        enabled: page.model !== null && !page.model.busy
                                 && page.model.serialError(addSerial.text) === ""
                                 && page.model.keyError(addSecretKey.text, true) === ""
                                 && page.model.keyError(addVendorKey.text, false) === ""
                                 && page.model.nameError(addName.text) === ""
                                 && page.model.tagsError(addTags.text) === ""
                        onClicked: page.saveAdd(false)
                    }

                    HButton {
                        objectName: "savedAddCancel"
                        kind: "ghost"
                        text: qsTr("Cancel")
                        onClicked: {
                            page.clearAddForm();
                            page.model.showList();
                        }
                    }
                }
            }
        }

        // ---- Import… review ---------------------------------------------------------------------
        ScrollView {
            id: importView

            objectName: "savedImportView"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.model !== null && page.model.view === "import"
            contentWidth: availableWidth

            FlashCard {
                width: Math.min(760, importView.availableWidth)
                title: qsTr("Import saved STICKERs")

                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: page.model ? qsTr("File: %1").arg(page.model.importFileName) : ""
                    color: Theme.textMuted
                    wrapMode: Text.WrapAnywhere
                }

                Label {
                    objectName: "savedImportSummary"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: page.model === null ? "" : page.model.importReady ? page.model.importSummary
                          : page.model.busy ? qsTr("Reading the file…") : ""
                    font: Theme.fontUiStrong
                    color: Theme.text
                    wrapMode: Text.Wrap
                }

                Label {
                    objectName: "savedImportIssues"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: page.model !== null && page.model.importIssues.length > 0
                    text: page.model ? page.model.importIssues.join("\n") : ""
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: page.model !== null && page.model.importConflicts.length > 0
                    spacing: Theme.spacingXs

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: qsTr("The file has a different key for these saved STICKERs:")
                        color: Theme.text
                        wrapMode: Text.Wrap
                    }

                    Label {
                        objectName: "savedImportConflicts"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: page.model ? page.model.importConflicts.join("\n") : ""
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                    }

                    RadioButton {
                        id: useFileKeys

                        objectName: "savedImportUseFileKeys"
                        text: qsTr("Use the file's keys (the replaced key is kept as the previous key)")
                    }

                    RadioButton {
                        id: keepSavedKeys

                        objectName: "savedImportKeepSavedKeys"
                        checked: true
                        text: qsTr("Keep the saved keys")
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    HButton {
                        objectName: "savedImportApply"
                        kind: "primary"
                        text: qsTr("Import")
                        enabled: page.model !== null && page.model.importCanApply
                        onClicked: page.model.applyImport(useFileKeys.checked)
                    }

                    HButton {
                        objectName: "savedImportCancel"
                        kind: "ghost"
                        text: qsTr("Cancel")
                        onClicked: page.model.showList()
                    }
                }
            }
        }

        // ---- Export… ---------------------------------------------------------------------------
        ScrollView {
            id: exportView

            objectName: "savedExportView"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.model !== null && page.model.view === "export"
            contentWidth: availableWidth

            FlashCard {
                width: Math.min(760, exportView.availableWidth)
                title: qsTr("Export saved STICKERs")

                RadioButton {
                    objectName: "savedExportWithoutKeys"
                    checked: page.model !== null && !page.model.exportWithKeys
                    text: qsTr("Without keys")
                    onToggled: if (checked) page.model.exportWithKeys = false
                }

                RadioButton {
                    objectName: "savedExportWithKeys"
                    checked: page.model !== null && page.model.exportWithKeys
                    text: qsTr("With keys")
                    onToggled: if (checked) page.model.exportWithKeys = true
                }

                WarningBanner {
                    objectName: "savedExportKeysWarning"
                    Layout.fillWidth: true
                    visible: page.model !== null && page.model.exportWithKeys
                    text: qsTr("The file contains the secret keys in plain text. Keep it safe.")
                }

                CheckBox {
                    objectName: "savedExportVendorKeys"
                    enabled: page.model !== null && page.model.exportWithKeys
                    checked: page.model !== null && page.model.exportVendorKeys
                    text: qsTr("Vendor keys")
                    onToggled: page.model.exportVendorKeys = checked
                }

                CheckBox {
                    objectName: "savedExportTags"
                    checked: page.model !== null && page.model.exportTags
                    text: qsTr("Tags")
                    onToggled: page.model.exportTags = checked
                }

                RadioButton {
                    objectName: "savedExportAll"
                    checked: page.model !== null && !page.model.exportSelection
                    text: qsTr("All saved STICKERs")
                    onToggled: if (checked) page.model.exportSelection = false
                }

                RadioButton {
                    objectName: "savedExportSelection"
                    enabled: page.model !== null && page.model.selectedCount > 0
                    checked: page.model !== null && page.model.exportSelection
                    text: page.model ? qsTr("The selected STICKERs (%1)").arg(page.model.selectedCount) : ""
                    onToggled: if (checked) page.model.exportSelection = true
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    HButton {
                        objectName: "savedExportSave"
                        kind: "primary"
                        text: qsTr("Export…")
                        enabled: page.model !== null && !page.model.busy
                        onClicked: {
                            exportDialog.selectedFile = exportDialog.currentFolder + "/" + page.model.exportFileName();
                            exportDialog.open();
                        }
                    }

                    HButton {
                        objectName: "savedExportCancel"
                        kind: "ghost"
                        text: qsTr("Cancel")
                        onClicked: page.model.showList()
                    }
                }
            }
        }
    }

    ConfirmDialog {
        id: deleteDialog

        objectName: "savedDeleteDialog"
        consequence: page.model ? page.model.deleteText() : ""
        acceptText: qsTr("Delete")
        destructive: true
        onAccepted: page.model.removeSelected()
    }

    ConfirmDialog {
        id: replaceDialog

        objectName: "savedReplaceKeyDialog"
        consequence: qsTr("The saved key is replaced by the one entered. With a wrong key the STICKER cannot be configured over NFC.")
        acceptText: qsTr("Replace")
        rejectText: qsTr("Cancel")
        destructive: true
        onAccepted: page.saveAdd(true)
    }

    FileDialog {
        id: importDialog

        title: qsTr("Import saved STICKERs")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Key files (*.csv)"), qsTr("All files (*)")]
        onAccepted: page.model.importFile(importDialog.selectedFile)
    }

    FileDialog {
        id: exportDialog

        title: qsTr("Export saved STICKERs")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("CSV files (*.csv)")]
        onAccepted: page.model.exportTo(exportDialog.selectedFile)
    }
}
