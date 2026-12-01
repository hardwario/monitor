// The Tools page of a STICKER tab (plan/features/0043-sticker-nfc-gui-tools.md steps 1-9; ADR-0457
// point 1, ADR-0455): the list of tools; a tool opens as a sub-page of Tools with Back ("Scan
// many", "History", "1-Wire slots", "LoRaWAN keys", Expert mode: "Debug tools") or as a wizard
// view of the tab ("Apply template", "Change secret key", "Vendor reset").
// The sub-pages stay instantiated, so their state survives a page or tab switch; a running scan or
// download goes on. Everything comes from StickerToolsViewModel; gets `tab` and `vm` from the
// PageHost (page contract).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: page

    property DeviceTabViewModel tab
    property StickerToolsViewModel vm
    // The last view model (the PageHost resets `vm` while a closed tab's page is torn down).
    property StickerToolsViewModel model: null
    readonly property string tool: page.model !== null ? page.model.currentTool : ""

    Binding on model {
        value: page.vm
        when: page.vm !== null
        restoreMode: Binding.RestoreNone
    }

    objectName: "stickerToolsPage"

    // Back: the 1-Wire slots ask first when they have changes.
    function goBack() {
        if (page.tool === "w1")
            w1Tool.requestBack();
        else
            page.model.back();
    }

    function openEntry(entry: var) {
        if (entry.wizard !== "")
            AppViewModel.launcher.start(entry.wizard, -1);
        else
            page.model.openTool(entry.id);
    }

    // The list of tools.
    ScrollView {
        id: listScroll

        objectName: "toolsList"
        anchors.fill: parent
        visible: page.model !== null && page.tool === ""
        contentWidth: availableWidth

        ColumnLayout {
            x: Theme.spacingXl
            width: Math.min(820, listScroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingM

            Item {
                implicitHeight: Theme.spacingS
            }

            Repeater {
                model: page.model ? page.model.tools : []

                delegate: AbstractButton {
                    id: entry

                    required property var modelData

                    objectName: "tool_" + entry.modelData.id
                    Layout.fillWidth: true
                    implicitHeight: entryColumn.implicitHeight + 2 * Theme.spacingL
                    focusPolicy: Qt.StrongFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: entry.modelData.title
                    Accessible.description: entry.modelData.description
                    onClicked: page.openEntry(entry.modelData)

                    background: Rectangle {
                        color: entry.hovered ? Theme.surface : Theme.bg
                        radius: Theme.radiusM
                        border.color: Theme.border

                        FocusRing {
                            control: entry
                        }
                    }

                    contentItem: RowLayout {
                        spacing: Theme.spacingM

                        ColumnLayout {
                            id: entryColumn

                            Layout.fillWidth: true
                            Layout.margins: Theme.spacingL
                            spacing: 2

                            Label {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: entry.modelData.title
                                font: Theme.fontUiStrong
                                color: Theme.text
                            }

                            Label {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: entry.modelData.description
                                color: Theme.textMuted
                                wrapMode: Text.Wrap
                            }
                        }

                        Icon {
                            Layout.rightMargin: Theme.spacingL
                            symbol: "expand"
                            rotation: -90
                            size: 16
                            color: Theme.textMuted
                        }
                    }
                }
            }
        }
    }

    // A tool: the header with Back, then the tool.
    ColumnLayout {
        anchors.fill: parent
        visible: page.model !== null && page.tool !== ""
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.spacingM
            Layout.leftMargin: Theme.spacingXl
            spacing: Theme.spacingM

            HButton {
                objectName: "toolBack"
                kind: "ghost"
                text: qsTr("Back")
                iconName: "up"
                Accessible.description: qsTr("Back to the list of tools")
                onClicked: page.goBack()
            }

            Label {
                objectName: "toolTitle"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: page.model ? page.model.currentTitle : ""
                font: Theme.fontTitle
                color: Theme.text
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            BatchTool {
                anchors.fill: parent
                visible: page.tool === "batch"
                batch: page.model ? page.model.batch : null
            }

            HistoryTool {
                anchors.fill: parent
                visible: page.tool === "history"
                history: page.model ? page.model.history : null
            }

            W1Tool {
                id: w1Tool

                anchors.fill: parent
                visible: page.tool === "w1"
                w1: page.model ? page.model.w1 : null
                onLeave: page.model.back()
            }

            LrwKeysTool {
                anchors.fill: parent
                visible: page.tool === "lrw-keys"
                keys: page.model ? page.model.lrwKeys : null
            }

            DebugTool {
                objectName: "debugTools"
                anchors.fill: parent
                visible: page.tool === "debug"
                debug: page.model ? page.model.debug : null
            }
        }
    }

    Keys.onEscapePressed: event => {
        if (page.tool !== "" && page.model !== null) {
            page.goBack();
            event.accepted = true;
        } else {
            event.accepted = false;
        }
    }
}
