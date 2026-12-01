// Device bar of a tab (ADR-0043, ADR-0052, ADR-0053; ADR-0233: no target box): probe, state text
// ("Connected", "Connecting…", "Reconnecting… (target not powered)", the busy page's text),
// Connect / Cancel / Disconnect (a remote support tab: Leave session / Join again, ADR-0429) and the ⋯ Advanced popover. Plan 0012: a Bluetooth tab shows the
// device chip (name · RSSI) with the Bluetooth icon. Plan 0014: Cancel of a running AI operation.
// Plan 0042: a STICKER tab shows its reader and the STICKER's state (StickerTabViewModel); it has
// no Connect / Disconnect and no Advanced options. ADR-0459: it has [Read again] and [Choose
// another device] (unsaved configuration changes ask first: Discard / Stay).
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
    readonly property bool sticker: bar.tab.transport === "nfc"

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
        spacing: Theme.spacingM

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
            Layout.maximumWidth: 280
            Layout.minimumWidth: 120
            Layout.preferredWidth: probeRow.implicitWidth + 2 * Theme.spacingM
            implicitHeight: 30
            radius: Theme.radiusM
            color: Theme.bg
            border.color: Theme.border
            Accessible.role: Accessible.StaticText
            Accessible.name: bar.sticker ? qsTr("NFC reader %1").arg(bar.tab.sticker.reader)
                           : bar.connection.isBle ? qsTr("Bluetooth device %1").arg(bar.connection.probeLabel)
                                                  : qsTr("Probe %1").arg(bar.connection.probeLabel)

            RowLayout {
                id: probeRow

                anchors.fill: parent
                anchors.leftMargin: Theme.spacingM
                anchors.rightMargin: Theme.spacingM
                spacing: Theme.spacingS

                Label {
                    visible: !bar.connection.isBle && !bar.sticker
                    text: qsTr("Probe")
                    color: Theme.textMuted
                }

                Icon {
                    visible: bar.connection.isBle || bar.sticker
                    symbol: bar.sticker ? "device" : "bluetooth"
                    color: Theme.textMuted
                    size: 18
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "probeLabel"
                    Layout.fillWidth: true
                    text: bar.sticker ? bar.tab.sticker.reader : bar.connection.probeLabel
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
                kind: bar.sticker ? bar.tab.sticker.stateKind : bar.connection.stateKind
            }

            BusyIndicator {
                visible: bar.sticker ? bar.tab.sticker.stateKind === "connecting" || bar.tab.sticker.stateKind === "busy"
                                     : bar.connection.stateKind === "connecting" || bar.connection.stateKind === "reconnecting"
                running: visible && !AppViewModel.reducedMotion
                implicitWidth: 18
                implicitHeight: 18
            }

            Label {
                id: stateLabel

                textFormat: Text.PlainText
                objectName: "stateText"
                Layout.fillWidth: true
                text: bar.sticker ? bar.tab.sticker.statusText : bar.connection.stateText
                color: (bar.sticker ? bar.tab.sticker.stateKind : bar.connection.stateKind) === "error" ? Theme.error : Theme.textMuted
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

        // ADR-0459: the NFC STICKER tab's actions.
        HButton {
            objectName: "stickerReadAgain"
            visible: !bar.choosing && bar.sticker
            text: qsTr("Read again")
            enabled: bar.tab.sticker.canReadAgain && bar.tab.busyPage === ""
            onClicked: bar.tab.sticker.readAgain()
        }

        HButton {
            objectName: "stickerChooseAnother"
            visible: !bar.choosing && bar.sticker
            text: qsTr("Choose another device")
            enabled: bar.tab.busyPage === ""
            onClicked: bar.tab.chooseAnotherDevice()
        }

        HButton {
            objectName: "chooseAnotherProbe"
            visible: !bar.choosing && !bar.sticker && bar.connection.canChooseAnotherProbe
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
            visible: !bar.choosing && !bar.sticker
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
            visible: !bar.choosing && !bar.sticker
            iconName: "more"
            text: qsTr("Advanced")
            display: AbstractButton.IconOnly
            checked: popover.visible
            onClicked: popover.visible ? popover.close() : popover.open()
        }
    }

    Connections {
        target: bar.tab

        function onChooseAnotherConfirmationNeeded(text: string) {
            chooseAnotherDialog.body = text;
            chooseAnotherDialog.open();
        }
    }

    // ADR-0459 (plan 0042, ADR-0456): unsaved configuration changes before another device.
    ConfirmDialog {
        id: chooseAnotherDialog

        objectName: "chooseAnotherDiscardDialog"
        title: qsTr("Discard the changes?")
        acceptText: qsTr("Discard")
        rejectText: qsTr("Stay")
        onAccepted: bar.tab.discardAndChooseAnotherDevice()
    }

    AdvancedPopover {
        id: popover

        connection: bar.connection
        x: bar.width - popover.width - Theme.spacingM
        y: bar.height - Theme.spacingXs
    }
}
