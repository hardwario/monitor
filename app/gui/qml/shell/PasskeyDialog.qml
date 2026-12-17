// The app's own Bluetooth passkey dialog (plan/features/0069 F1b, ADR-0471; Linux), one instance
// per device tab. Thin: it opens on ConnectionViewModel.passkeyRequested (prefilled with the
// profile's default passkey), closes on passkeyClosed, and passes the typed text to
// submitPasskey() / cancelPasskey(); the view model validates (passkeyError) and answers.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Dialog {
    id: dialog

    objectName: "passkeyDialog"
    property DeviceTabViewModel tab: null
    property int tabIndex: -1
    readonly property ConnectionViewModel connection: dialog.tab ? dialog.tab.connection : null

    parent: Overlay.overlay
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(480, (parent ? parent.width : 480) - 2 * Theme.spacingXl)
    padding: Theme.spacingXl
    closePolicy: Popup.CloseOnEscape
    title: qsTr("Bluetooth pairing")
    background: Rectangle {
        color: Theme.surfaceRaised
        radius: Theme.radiusL
        border.color: Theme.border
    }
    onOpened: {
        passkeyField.forceActiveFocus();
        passkeyField.selectAll();
    }
    // Esc and closing from outside cancel; the view model ignores a dialog it closed itself.
    onRejected: {
        if (dialog.connection && dialog.connection.passkeyOpen)
            dialog.connection.cancelPasskey();
    }

    Connections {
        target: dialog.connection

        function onPasskeyRequested(deviceName: string, defaultPasskey: string) {
            if (dialog.tabIndex >= 0)
                AppViewModel.currentTab = dialog.tabIndex;
            passkeyField.text = defaultPasskey;
            dialog.open();
        }
        function onPasskeyClosed() {
            dialog.close();
        }
    }

    header: Label {
        textFormat: Text.PlainText
        objectName: "passkeyTitle"
        text: dialog.title
        font: Theme.fontTitle
        color: Theme.text
        wrapMode: Text.Wrap
        padding: Theme.spacingXl
        bottomPadding: 0
    }

    contentItem: ColumnLayout {
        spacing: Theme.spacingS

        Label {
            textFormat: Text.PlainText
            objectName: "passkeyPrompt"
            Layout.fillWidth: true
            text: dialog.connection ? dialog.connection.passkeyPrompt : ""
            color: Theme.text
            wrapMode: Text.Wrap
        }

        TextField {
            id: passkeyField

            objectName: "passkeyField"
            Layout.fillWidth: true
            font: Theme.fontMono
            inputMethodHints: Qt.ImhDigitsOnly
            maximumLength: 6
            Accessible.name: qsTr("Passkey")
            onAccepted: {
                if (dialog.connection)
                    dialog.connection.submitPasskey(passkeyField.text);
            }
        }

        Label {
            objectName: "passkeyError"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: text !== ""
            text: dialog.connection ? dialog.connection.passkeyError : ""
            color: Theme.error
            wrapMode: Text.Wrap
        }

        Label {
            objectName: "passkeyNote"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: dialog.connection ? dialog.connection.passkeyHint : ""
            color: Theme.textMuted
            font: Theme.fontUiSmall
            wrapMode: Text.Wrap
        }
    }

    footer: Flow {
        layoutDirection: Qt.RightToLeft
        spacing: Theme.spacingS
        padding: Theme.spacingXl
        topPadding: 0

        HButton {
            objectName: "passkeyPair"
            kind: "primary"
            text: qsTr("Pair")
            onClicked: {
                if (dialog.connection)
                    dialog.connection.submitPasskey(passkeyField.text);
            }
        }

        HButton {
            objectName: "passkeyCancel"
            text: qsTr("Cancel")
            onClicked: dialog.reject()
        }
    }
}
