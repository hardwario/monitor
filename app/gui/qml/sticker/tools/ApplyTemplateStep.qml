// The Embedded steps "sticker-apply-template" of the "Apply template" wizard
// (plan/features/0043-sticker-nfc-gui-tools.md step 2; ADR-0457 point 2): the progress of reading
// and writing, the differences between the STICKER and the template (changed rows first, the
// alarms a template removes), what the migration of an older template changed, the error and the
// result. Bound to StickerApplyTemplateWizard (`vm`); presentation only.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

ColumnLayout {
    id: step

    property StickerApplyTemplateWizard vm: null
    // Plan 0056 (embedded contract): the WizardViewModel showing this control (set by WizardView).
    property WizardViewModel host: null
    property errorInfo noError

    objectName: "applyTemplateStep"
    spacing: Theme.spacingM

    Label {
        objectName: "applyTemplateName"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: step.vm ? qsTr("Template: %1").arg(step.vm.templateName) : ""
        font: Theme.fontUiStrong
        color: Theme.text
        elide: Text.ElideRight
    }

    RowLayout {
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.statusText !== ""
        spacing: Theme.spacingM

        BusyIndicator {
            visible: step.vm !== null && step.vm.busy
            running: visible && !AppViewModel.reducedMotion
            implicitWidth: 24
            implicitHeight: 24
        }

        Label {
            objectName: "applyTemplateStatus"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: step.vm ? step.vm.statusText : ""
            color: Theme.text
            wrapMode: Text.Wrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
        }
    }

    WarningBanner {
        objectName: "applyTemplateNotes"
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.notes.length > 0
        text: step.vm ? qsTr("This template comes from older firmware and was converted:") + "\n" + step.vm.notes.join("\n") : ""
    }

    ErrorPanel {
        objectName: "applyTemplateError"
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.error.valid
        error: step.vm ? step.vm.error : step.noError
        compact: true
        tabIndex: -1
    }

    Label {
        objectName: "applyTemplateResult"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        text: step.vm ? step.vm.resultText : ""
        color: step.vm !== null && step.vm.succeeded ? Theme.success : Theme.text
        wrapMode: Text.Wrap
    }

    // The differences (the review step): the header, then one row per setting.
    RowLayout {
        objectName: "applyTemplateDifferences"
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.differences.length > 0 && step.vm.resultText === ""
        spacing: Theme.spacingM

        Item {
            implicitWidth: 3
        }

        Label {
            textFormat: Text.PlainText
            Layout.preferredWidth: 220
            text: qsTr("Setting")
            font: Theme.fontUiStrong
            color: Theme.textMuted
        }

        Label {
            textFormat: Text.PlainText
            Layout.preferredWidth: 220
            text: qsTr("On the STICKER")
            font: Theme.fontUiStrong
            color: Theme.textMuted
        }

        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Template")
            font: Theme.fontUiStrong
            color: Theme.textMuted
        }
    }

    Repeater {
        model: step.vm !== null && step.vm.resultText === "" ? step.vm.differences : []

        delegate: RowLayout {
            id: difference

            required property var modelData
            required property int index

            objectName: "difference_" + difference.index
            Layout.fillWidth: true
            spacing: Theme.spacingM

            Rectangle {
                Layout.fillHeight: true
                implicitWidth: 3
                radius: 1
                color: difference.modelData.changed ? Theme.accent : "transparent"
            }

            Label {
                textFormat: Text.PlainText
                Layout.preferredWidth: 220
                text: difference.modelData.setting
                color: Theme.text
                font: difference.modelData.changed ? Theme.fontUiStrong : Theme.fontUi
                wrapMode: Text.Wrap
            }

            Label {
                textFormat: Text.PlainText
                Layout.preferredWidth: 220
                text: difference.modelData.device
                color: Theme.textMuted
                wrapMode: Text.Wrap
            }

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: difference.modelData.changed ? "→ " + difference.modelData.value : qsTr("unchanged")
                color: difference.modelData.changed ? Theme.text : Theme.textMuted
                wrapMode: Text.Wrap
            }
        }
    }
}
