// Device bar of a tab (ADR-0043, ADR-0052, ADR-0053; ADR-0233: no target box): probe, state text
// ("Connected", "Connecting…", "Reconnecting… (target not powered)", the busy page's text),
// Connect / Cancel / Disconnect (a remote support tab: Leave session / Join again, ADR-0429) and the ⋯ Advanced popover. Plan 0012: a Bluetooth tab shows the
// device chip (name · RSSI) with the Bluetooth icon. Plan 0014: Cancel of a running AI operation.
// Plan 0073 (ADR-0485): right of the state, the device actions Share with support…, Reset ▾ and
// Reconnect (moved from the console toolbar).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Rectangle {
    id: bar

    required property DeviceTabViewModel tab
    readonly property ConnectionViewModel connection: bar.tab.connection
    readonly property bool choosing: bar.tab.state === DeviceTabViewModel.ChoosingDevice
    // Plan 0073 C1 (ADR-0485): Share, Reset and Reconnect act through the console's view model.
    readonly property ConsoleViewModel consoleVm: bar.tab.console
    readonly property bool compact: AppViewModel.railCompact

    implicitHeight: Theme.deviceBarHeight
    // Plan 0052: the J-Link firmware update view covers the page area, not the bar; its probe is
    // reserved, so the bar's actions wait until it has closed (the dialog blocked them before).
    enabled: AppViewModel.overlayView !== "probeFirmware"
    color: Theme.surface

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingM
        anchors.rightMargin: Theme.spacingS
        // Plan 0073: tighter below the compact width, so that the device actions fit at 960 px.
        spacing: bar.compact ? Theme.spacingS : Theme.spacingM

        Label {
            objectName: "chooseDeviceLabel"
            visible: bar.choosing
            text: qsTr("Choose device")
            color: Theme.textMuted
        }

        // Probe chip.
        Rectangle {
            objectName: "probeChip"
            visible: !bar.choosing
            // Plan 0073: narrower below the compact width (the label elides in the middle), so that
            // the state keeps room beside the device actions.
            Layout.maximumWidth: bar.compact ? 180 : 280
            Layout.minimumWidth: 120
            Layout.preferredWidth: probeRow.implicitWidth + 2 * Theme.spacingM
            implicitHeight: 30
            radius: Theme.radiusM
            color: Theme.bg
            border.color: Theme.border
            Accessible.role: Accessible.StaticText
            Accessible.name: bar.connection.isBle ? qsTr("Bluetooth device %1").arg(bar.connection.probeLabel)
                                                  : qsTr("Probe %1").arg(bar.connection.probeLabel)

            RowLayout {
                id: probeRow

                anchors.fill: parent
                anchors.leftMargin: Theme.spacingM
                anchors.rightMargin: Theme.spacingM
                spacing: Theme.spacingS

                Label {
                    visible: !bar.connection.isBle
                    text: qsTr("Probe")
                    color: Theme.textMuted
                }

                Icon {
                    visible: bar.connection.isBle
                    symbol: "bluetooth"
                    color: Theme.textMuted
                    size: 18
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "probeLabel"
                    Layout.fillWidth: true
                    text: bar.connection.probeLabel
                    color: Theme.text
                    elide: Text.ElideMiddle
                }
            }
        }

        RowLayout {
            visible: !bar.choosing
            Layout.fillWidth: true
            Layout.minimumWidth: 80
            spacing: Theme.spacingS

            StateDot {
                kind: bar.connection.stateKind
            }

            BusyIndicator {
                visible: bar.connection.stateKind === "connecting" || bar.connection.stateKind === "reconnecting"
                running: visible && !AppViewModel.reducedMotion
                implicitWidth: 18
                implicitHeight: 18
            }

            Label {
                id: stateLabel

                textFormat: Text.PlainText
                objectName: "stateText"
                Layout.fillWidth: true
                text: bar.connection.stateText
                color: bar.connection.stateKind === "error" ? Theme.error : Theme.textMuted
                // Two lines rather than an elided cause (Czech at 960 px, review S13).
                wrapMode: Text.Wrap
                maximumLineCount: 2
                lineHeight: 0.95
                elide: Text.ElideRight
                Accessible.role: Accessible.StatusBar
                Accessible.name: stateLabel.text
                onTextChanged: if (bar.tab === AppViewModel.currentTabViewModel) Accessible.announce(stateLabel.text)
                Accessible.description: bar.connection.pairingPending ? bar.connection.passkeyHint : ""
                HToolTip {
                    // Plan 0012: while the system asks for the passkey, the profile's hint.
                    visible: stateHover.hovered && (stateLabel.truncated || bar.connection.pairingPending)
                    text: bar.connection.pairingPending ? stateLabel.text + "\n" + bar.connection.passkeyHint : stateLabel.text
                }

                HoverHandler {
                    id: stateHover
                }
            }
        }

        Item {
            visible: bar.choosing
            Layout.fillWidth: true
        }

        // Plan 0073 C1, C2 (ADR-0485): the device actions, on every page of the tab. Share is the
        // main action (primary, always labelled); Reset ▾ (J-Link only) and Reconnect show icons
        // only below the compact width. Reset stays disabled while an operation runs (canReset).
        RowLayout {
            objectName: "deviceActions"
            visible: !bar.choosing && bar.consoleVm !== null
            spacing: Theme.spacingXs
            Accessible.role: Accessible.ToolBar
            Accessible.name: qsTr("Device actions")

            // Plan 0044: share this console with HARDWARIO Support (not in a remote tab).
            HButton {
                objectName: "shareButton"
                kind: "primary"
                // Below the compact width the label alone (it stays readable, ADR-0485).
                iconName: bar.compact ? "" : "share"
                Layout.minimumWidth: implicitWidth
                text: bar.tab.remoteShare.sharing ? qsTr("Sharing…") : qsTr("Share with support…")
                visible: bar.tab.transport !== "remote"
                enabled: bar.tab.remoteShare.available && !bar.tab.remoteShare.sharing
                onClicked: AppViewModel.openView("share") // plan 0052: a view of the page area
            }

            HToolButton {
                id: resetButton

                objectName: "resetButton"
                iconName: "reset"
                text: qsTr("Reset")
                compact: bar.compact
                // Plan 0012: not over Bluetooth (no Reset capability).
                visible: bar.consoleVm !== null && bar.consoleVm.hasReset
                enabled: bar.consoleVm !== null && bar.consoleVm.canReset
                Accessible.description: qsTr("Opens the reset menu")
                onClicked: resetMenu.popup(resetButton, 0, resetButton.height)

                Menu {
                    id: resetMenu

                    MenuItem {
                        objectName: "resetGo"
                        text: qsTr("Reset")
                        onTriggered: bar.consoleVm.reset(false)
                    }

                    MenuItem {
                        objectName: "resetHalt"
                        text: qsTr("Reset and halt")
                        onTriggered: bar.consoleVm.reset(true)
                    }
                }
            }

            HToolButton {
                objectName: "reconnectButton"
                iconName: "reconnect"
                text: qsTr("Reconnect")
                shortcutId: "device.reconnect"
                compact: bar.compact
                enabled: bar.consoleVm !== null && bar.consoleVm.canReconnect
                onClicked: bar.consoleVm.reconnect()
            }
        }

        HButton {
            objectName: "chooseAnotherProbe"
            visible: !bar.choosing && bar.connection.canChooseAnotherProbe
            text: bar.connection.isBle ? qsTr("Choose another device") : qsTr("Choose another probe")
            onClicked: bar.connection.chooseAnotherProbe()
        }

        // Plan 0014 (ADR-0105, ADR-0244): cancels a running AI operation (the tool call ends with
        // `cancelled`).
        HButton {
            objectName: "aiCancel"
            visible: bar.tab.busyPage === "ai"
            text: qsTr("Cancel")
            Accessible.name: qsTr("Cancel the AI operation")
            onClicked: McpController.cancelOperation(bar.tab)
        }

        // ADR-0429: a remote support tab has Leave session / Join again. A disabled button gets no
        // hover, so the item around it shows why it waits (actionBlockedReason).
        Item {
            visible: !bar.choosing
            implicitWidth: connectionAction.implicitWidth
            implicitHeight: connectionAction.implicitHeight

            HButton {
                id: connectionAction

                objectName: "connectionAction"
                anchors.fill: parent
                kind: bar.connection.action === "connect" || bar.connection.action === "join" ? "primary" : "normal"
                enabled: bar.connection.actionEnabled
                text: bar.connection.action === "connect" ? qsTr("Connect")
                    : bar.connection.action === "cancel" ? qsTr("Cancel")
                    : bar.connection.action === "leave" ? qsTr("Leave session")
                    : bar.connection.action === "join" ? qsTr("Join again") : qsTr("Disconnect")
                toolTipText: AppViewModel.shortcuts.tooltip(text, "device.toggle")
                Accessible.description: bar.connection.actionBlockedReason !== "" ? bar.connection.actionBlockedReason : toolTipText
                onClicked: bar.connection.triggerAction()
            }

            HoverHandler {
                id: connectionActionHover
            }

            HToolTip {
                objectName: "connectionActionBlocked"
                visible: connectionActionHover.hovered && bar.connection.actionBlockedReason !== ""
                text: bar.connection.actionBlockedReason
            }
        }

        HToolButton {
            id: moreButton

            objectName: "advancedButton"
            visible: !bar.choosing
            iconName: "more"
            text: qsTr("Advanced")
            display: AbstractButton.IconOnly
            checked: popover.visible
            onClicked: popover.visible ? popover.close() : popover.open()
        }
    }

    AdvancedPopover {
        id: popover

        connection: bar.connection
        x: bar.width - popover.width - Theme.spacingM
        y: bar.height - Theme.spacingXs
    }
}
