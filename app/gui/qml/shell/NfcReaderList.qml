// The NFC view of "Choose device" (plan/features/0042-sticker-nfc-gui-core.md, ADR-0348): the
// PC/SC readers with their tag state ("Tag present" / "No tag", "In use (tab 2)"), a status line
// ("Place the STICKER on the reader." → "Reading STICKER…") and the read error. No reader: the
// empty state with the install hint and [Run checks] (the diagnostic report, which runs the
// environment checks of `hwio doctor`). Everything comes from NfcPickerViewModel. Plan 0058 (C4): a
// STICKER with firmware 1.4 (sticker.legacy_firmware) offers [Update over J-Link…] (the tab opens
// Connect via J-Link with STICKER preselected, `updateOverJLink`).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: view

    required property NfcPickerViewModel picker

    // Plan 0058 (C4): [Update over J-Link…] of the read error.
    signal updateOverJLink
    readonly property bool serviceMissing: view.picker.serviceError.valid
    readonly property bool noReaders: view.picker.scanned && view.picker.readers.count === 0 && !view.serviceMissing

    objectName: "nfcView"

    EmptyState {
        objectName: "noNfcReaderState"
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.spacingXl, 520)
        visible: view.noReaders
        iconName: "device"
        headline: qsTr("No NFC reader")
        text: qsTr("No NFC reader. Connect one; on Linux install pcscd and libccid, then re-plug it.")
        actionText: qsTr("Run checks")
        onActionTriggered: AppViewModel.openView("report")

        HButton {
            objectName: "nfcRefresh"
            Layout.alignment: Qt.AlignHCenter
            kind: "ghost"
            text: qsTr("Refresh")
            onClicked: view.picker.refresh()
        }
    }

    ScrollView {
        id: scroll

        anchors.fill: parent
        visible: !view.noReaders
        contentWidth: availableWidth

        ColumnLayout {
            x: Math.max(Theme.spacingXl, (scroll.availableWidth - width) / 2)
            width: Math.min(820, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingS
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingXs

                Label {
                    objectName: "nfcTitle"
                    Layout.fillWidth: true
                    text: qsTr("Read a STICKER")
                    font: Theme.fontTitle
                    color: Theme.text
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("NFC readers connected to this computer. The list refreshes automatically.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }
            }

            ErrorPanel {
                objectName: "nfcServiceError"
                Layout.fillWidth: true
                error: view.picker.serviceError
                primaryAction: ErrorAction.Retry
                onActionTriggered: view.picker.refresh()
            }

            Rectangle {
                objectName: "nfcReaderList"
                Layout.fillWidth: true
                visible: !view.serviceMissing && view.picker.readers.count > 0
                implicitHeight: readerColumn.implicitHeight + 2
                radius: Theme.radiusM
                color: Theme.bg
                border.color: Theme.border
                Accessible.role: Accessible.List
                Accessible.name: qsTr("NFC readers")

                ColumnLayout {
                    id: readerColumn

                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 1
                    spacing: 0

                    Repeater {
                        model: view.picker.readers

                        delegate: AbstractButton {
                            id: readerRow

                            required property int index
                            required property string name
                            required property bool tagPresent
                            required property int inUseTab
                            readonly property bool selected: view.picker.selectedRow === readerRow.index

                            objectName: "nfcReaderRow"
                            Layout.fillWidth: true
                            implicitHeight: rowContent.implicitHeight + 2 * Theme.spacingM
                            focusPolicy: Qt.StrongFocus
                            Accessible.role: Accessible.RadioButton
                            Accessible.checked: readerRow.selected
                            Accessible.name: readerRow.name + ", " + stateLabel.text
                            onClicked: view.picker.choose(readerRow.index)

                            background: Rectangle {
                                color: readerRow.selected ? Theme.accentSoft : (readerRow.hovered ? Theme.surface : "transparent")
                                radius: Theme.radiusM

                                FocusRing {
                                    control: readerRow
                                }
                            }

                            contentItem: RowLayout {
                                id: rowContent

                                spacing: Theme.spacingM

                                Item {
                                    implicitWidth: Theme.spacingS
                                }

                                Icon {
                                    symbol: "device"
                                    color: readerRow.selected ? Theme.accent : Theme.textMuted
                                }

                                Label {
                                    textFormat: Text.PlainText
                                    objectName: "nfcReaderName"
                                    Layout.fillWidth: true
                                    text: readerRow.name
                                    color: Theme.text
                                    elide: Text.ElideMiddle
                                }

                                Label {
                                    id: stateLabel

                                    textFormat: Text.PlainText
                                    objectName: "nfcReaderState"
                                    text: readerRow.inUseTab > 0 ? qsTr("In use (tab %1)").arg(readerRow.inUseTab)
                                                                 : readerRow.tagPresent ? qsTr("Tag present") : qsTr("No tag")
                                    color: readerRow.tagPresent ? Theme.text : Theme.textMuted
                                }

                                Item {
                                    implicitWidth: Theme.spacingS
                                }
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !view.serviceMissing && view.picker.statusText !== ""
                spacing: Theme.spacingS

                BusyIndicator {
                    visible: view.picker.reading
                    running: visible && !AppViewModel.reducedMotion
                    implicitWidth: 20
                    implicitHeight: 20
                }

                Label {
                    id: statusLabel

                    textFormat: Text.PlainText
                    objectName: "nfcStatus"
                    Layout.fillWidth: true
                    text: view.picker.statusText
                    color: Theme.text
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: statusLabel.text
                }
            }

            ErrorPanel {
                objectName: "nfcReadError"
                Layout.fillWidth: true
                error: view.picker.readError
                primaryAction: ErrorAction.Retry
                customActionText: view.picker.readErrorActionText
                onCustomActionTriggered: view.updateOverJLink()
                onActionTriggered: view.picker.retry()
            }

            HButton {
                objectName: "nfcKeyFileHelp"
                Layout.alignment: Qt.AlignRight
                kind: "ghost"
                text: qsTr("About STICKER over NFC ↗")
                onClicked: Qt.openUrlExternally(AppViewModel.docsLink("sticker-nfc"))
            }

            Item {
                implicitHeight: Theme.spacingS
            }
        }
    }
}
