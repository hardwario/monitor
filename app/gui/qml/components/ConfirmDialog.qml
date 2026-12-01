// Confirmation of a destructive or interrupting action (ADR-0038, design system § 5): the title
// as a question, what will be lost (bulleted), the consequence in bold, Cancel (default, Esc) and
// a button that repeats the action ("Erase everything"), red when destructive. No "don't ask
// again". Plan 0058 (ADR-0407): a typed confirmation - `confirmPrompt` ("Type “erase” to
// confirm.") shows a text field that is empty whenever the dialog opens; the owner decides with
// `typedAccepted` (bound to its view model's check of `typedText`) whether accept is enabled.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Dialog {
    id: dialog

    property string body: ""
    property list<string> items: []
    property string consequence: ""
    property string acceptText: qsTr("OK")
    property string rejectText: qsTr("Cancel")
    property bool destructive: true
    // Plan 0051 (ADR-0381): an optional third button between the two ("" = none), the recommended
    // way out (primary); `alternative` is emitted and the dialog closes.
    property string alternativeText: ""
    // Plan 0058: "" = no typed confirmation.
    property string confirmPrompt: ""
    readonly property string typedText: typedField.text
    property bool typedAccepted: true

    signal alternative

    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(480, (parent ? parent.width : 480) - 2 * Theme.spacingXl)
    padding: Theme.spacingXl
    closePolicy: Popup.CloseOnEscape
    background: Rectangle {
        color: Theme.surfaceRaised
        radius: Theme.radiusL
        border.color: Theme.border
    }
    onAboutToShow: typedField.clear()
    onOpened: rejectButton.forceActiveFocus()

    header: Label {
        textFormat: Text.PlainText
        objectName: "dialogTitle"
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
            objectName: "dialogBody"
            Layout.fillWidth: true
            visible: dialog.body !== ""
            text: dialog.body
            color: Theme.text
            wrapMode: Text.Wrap
        }

        Repeater {
            model: dialog.items

            delegate: Label {
                textFormat: Text.PlainText
                required property string modelData

                Layout.fillWidth: true
                Layout.leftMargin: Theme.spacingM
                text: "• " + modelData
                color: Theme.text
                wrapMode: Text.Wrap
            }
        }

        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: dialog.consequence !== ""
            text: dialog.consequence
            font: Theme.fontUiStrong
            color: Theme.text
            wrapMode: Text.Wrap
        }

        Label {
            textFormat: Text.PlainText
            objectName: "dialogConfirmPrompt"
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacingS
            visible: dialog.confirmPrompt !== ""
            text: dialog.confirmPrompt
            color: Theme.text
            wrapMode: Text.Wrap
        }

        TextField {
            id: typedField

            objectName: "dialogConfirmField"
            Layout.fillWidth: true
            visible: dialog.confirmPrompt !== ""
            Accessible.name: dialog.confirmPrompt
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            onAccepted: if (dialog.typedAccepted) dialog.accept()
        }
    }

    footer: Flow {
        layoutDirection: Qt.RightToLeft
        spacing: Theme.spacingS
        padding: Theme.spacingXl
        topPadding: 0

        HButton {
            objectName: "dialogAccept"
            kind: dialog.destructive ? "danger" : "primary"
            text: dialog.acceptText
            enabled: dialog.confirmPrompt === "" || dialog.typedAccepted
            onClicked: dialog.accept()
        }

        HButton {
            objectName: "dialogAlternative"
            visible: dialog.alternativeText !== ""
            kind: "primary"
            text: dialog.alternativeText
            onClicked: {
                dialog.close();
                dialog.alternative();
            }
        }

        HButton {
            id: rejectButton

            objectName: "dialogReject"
            text: dialog.rejectText
            onClicked: dialog.reject()
        }
    }
}
