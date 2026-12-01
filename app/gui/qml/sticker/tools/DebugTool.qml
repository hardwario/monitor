// The debug tools of the STICKER Tools page, Expert mode only (plan/features/0043-sticker-nfc-gui-
// tools.md step 9; ADR-0455): the raw NFC console (hex frames, "cycle", lock commands refused,
// ≤ 1000 lines), "Re-arm claim" and "Write claim code" (an inline token field). The claim
// commands ask first (ConfirmDialog: the STICKER restarts and anyone with the token can claim it).
// Everything comes from StickerDebugToolsViewModel.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: tool

    property StickerDebugToolsViewModel debug: null
    property string pendingToken: ""
    property errorInfo noError
    // Tests.
    readonly property alias claimDialog: claimDialog

    objectName: "debugTool"

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingXl
        anchors.rightMargin: Theme.spacingXl
        anchors.topMargin: Theme.spacingL
        anchors.bottomMargin: Theme.spacingL
        spacing: Theme.spacingM

        ErrorPanel {
            Layout.fillWidth: true
            visible: tool.debug !== null && tool.debug.error.valid
            error: tool.debug ? tool.debug.error : tool.noError
            compact: true
            tabIndex: -1
        }

        // Claim.
        FlashCard {
            objectName: "debugClaim"
            Layout.fillWidth: true
            title: qsTr("Claim")

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingS

                HButton {
                    objectName: "debugRearmClaim"
                    text: qsTr("Re-arm claim")
                    enabled: tool.debug !== null && tool.debug.canClaim
                    onClicked: {
                        tool.pendingToken = "";
                        claimDialog.open();
                    }
                }

                TextField {
                    id: tokenField

                    objectName: "debugClaimToken"
                    Layout.fillWidth: true
                    font: Theme.fontMonoSmall
                    maximumLength: 64
                    placeholderText: qsTr("Claim code (32 hexadecimal digits)")
                    Accessible.name: qsTr("Claim code")
                }

                HButton {
                    objectName: "debugWriteClaim"
                    text: qsTr("Write claim code")
                    enabled: tool.debug !== null && tool.debug.canClaim && tool.debug.tokenError(tokenField.text) === ""
                    onClicked: {
                        tool.pendingToken = tokenField.text;
                        claimDialog.open();
                    }
                }
            }

            Label {
                objectName: "debugClaimTokenError"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                readonly property string error: tool.debug && tokenField.text !== "" ? tool.debug.tokenError(tokenField.text) : ""
                visible: error !== ""
                text: error
                font: Theme.fontUiSmall
                color: Theme.error
            }

            Label {
                objectName: "debugClaimResult"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: text !== ""
                text: tool.debug !== null && tool.debug.claiming ? qsTr("Opening the claim window…")
                      : tool.debug ? tool.debug.claimText : ""
                color: Theme.text
                wrapMode: Text.Wrap
            }
        }

        // The raw NFC console.
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            Label {
                textFormat: Text.PlainText
                text: qsTr("Raw NFC console")
                font: Theme.fontUiStrong
                color: Theme.text
            }

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: tool.debug ? tool.debug.fieldRecoveryText : ""
                font: Theme.fontUiSmall
                color: Theme.textMuted
                elide: Text.ElideRight
            }

            HButton {
                objectName: "debugConsoleOpen"
                visible: tool.debug !== null && !tool.debug.consoleOpen
                enabled: tool.debug !== null && tool.debug.canOpenConsole
                text: qsTr("Open console")
                Accessible.description: qsTr("Stops the STICKER session and sends raw ISO 15693 frames.")
                onClicked: tool.debug.openConsole()
            }

            HButton {
                objectName: "debugConsoleClose"
                visible: tool.debug !== null && (tool.debug.consoleOpen || tool.debug.consoleOpening)
                text: qsTr("Close console")
                onClicked: tool.debug.closeConsole()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.consoleBg
            radius: Theme.radiusM
            border.color: Theme.border

            ListView {
                id: lines

                objectName: "debugConsoleLines"
                anchors.fill: parent
                anchors.margins: Theme.spacingS
                clip: true
                model: tool.debug ? tool.debug.lines : []
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                onCountChanged: lines.positionViewAtEnd()

                delegate: Label {
                    required property string modelData

                    textFormat: Text.PlainText
                    width: lines.width
                    text: modelData
                    font: Theme.fontMonoSmall
                    color: Theme.text
                    wrapMode: Text.WrapAnywhere
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            TextField {
                id: frameField

                objectName: "debugConsoleInput"
                Layout.fillWidth: true
                enabled: tool.debug !== null && tool.debug.consoleOpen
                font: Theme.fontMonoSmall
                placeholderText: qsTr("A frame in hex (flags command [mfg] params, no CRC), e.g. 02 AD 02 02, or \"cycle\"")
                Accessible.name: qsTr("Frame to send")
                onAccepted: if (sendButton.enabled) sendButton.clicked()
            }

            HButton {
                id: sendButton

                objectName: "debugConsoleSend"
                kind: "primary"
                enabled: tool.debug !== null && tool.debug.consoleOpen && !tool.debug.sending && frameField.text.trim() !== ""
                text: qsTr("Send")
                onClicked: {
                    tool.debug.send(frameField.text);
                    frameField.clear();
                }
            }

            HButton {
                objectName: "debugConsoleClear"
                kind: "ghost"
                text: qsTr("Clear")
                onClicked: tool.debug.clearLines()
            }
        }
    }

    ConfirmDialog {
        id: claimDialog

        objectName: "debugClaimDialog"
        title: tool.pendingToken === "" ? qsTr("Re-arm the claim?") : qsTr("Write the claim code?")
        consequence: qsTr("The claim window of the STICKER opens again (anyone with the claim code can claim it) and the STICKER restarts.")
        acceptText: tool.pendingToken === "" ? qsTr("Re-arm claim") : qsTr("Write claim code")
        destructive: true
        onAccepted: {
            if (tool.pendingToken === "")
                tool.debug.rearmClaim();
            else
                tool.debug.writeClaimCode(tool.pendingToken);
            tool.pendingToken = "";
        }
        onRejected: tool.pendingToken = ""
    }
}
