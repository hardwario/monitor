// The Embedded steps "sticker-key-change" of the wizards "Change secret key" and "Vendor reset"
// (plan/features/0043-sticker-nfc-gui-tools.md step 8; ADR-0457 point 3, ADR-0344): the confirm
// text naming the key file, the progress (the restart window, "Lift the STICKER and place it
// back."), the result naming the key that is valid now, and the error. Bound to
// StickerKeyChangeWizard (`vm`); presentation only. No key ever reaches this control.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

ColumnLayout {
    id: step

    property StickerKeyChangeWizard vm: null
    // Plan 0056 (embedded contract): the WizardViewModel showing this control (set by WizardView).
    property WizardViewModel host: null
    property errorInfo noError

    objectName: "keyChangeStep"
    spacing: Theme.spacingM

    // Confirm.
    Label {
        objectName: "keyChangeConfirm"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: step.vm !== null && !step.vm.running && step.vm.validKey === ""
        text: step.vm ? step.vm.confirmText : ""
        color: Theme.text
        wrapMode: Text.Wrap
    }

    Label {
        objectName: "keyChangeFile"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.validKey === "" && !step.vm.running
        text: step.vm ? qsTr("Key file: %1").arg(step.vm.keyFile) : ""
        font: Theme.fontMonoSmall
        color: Theme.textMuted
        wrapMode: Text.WrapAnywhere
    }

    // Progress.
    RowLayout {
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.running
        spacing: Theme.spacingM

        BusyIndicator {
            running: parent.visible && !AppViewModel.reducedMotion
            implicitWidth: 24
            implicitHeight: 24
        }

        Label {
            objectName: "keyChangeProgress"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: step.vm ? step.vm.progressText : ""
            color: Theme.text
            wrapMode: Text.Wrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
        }
    }

    // Result.
    Label {
        objectName: "keyChangeResult"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        text: step.vm ? step.vm.resultText : ""
        color: step.vm !== null && step.vm.succeeded ? Theme.success
               : step.vm !== null && step.vm.outcomeUnknown ? Theme.warning : Theme.text
        wrapMode: Text.Wrap
    }

    Label {
        objectName: "keyChangeValidKey"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        text: step.vm === null ? ""
              : step.vm.validKey === "new" ? qsTr("Valid now: the new key (in the key file).")
              : step.vm.validKey === "old" ? qsTr("Valid now: the old key (in the key file).")
              : step.vm.validKey === "unknown" ? qsTr("Valid now: not known yet; the key file keeps both keys.")
              : ""
        font: Theme.fontUiStrong
        color: Theme.text
        wrapMode: Text.Wrap
    }

    ErrorPanel {
        objectName: "keyChangeError"
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.error.valid
        error: step.vm ? step.vm.error : step.noError
        compact: true
        tabIndex: -1
    }
}
