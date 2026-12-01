// The Embedded step "sticker-alarm-condition" of the STICKER alarm wizard (plan 0042 step 5,
// ADR-0411, ADR-0456): the condition of the chosen value (a threshold band, a state trigger or a
// count) and the hold time. The texts typed go to StickerAlarmWizard (`vm`), which validates them
// when the step is finished; presentation only.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

ColumnLayout {
    id: step

    property StickerAlarmWizard vm: null
    // Plan 0056 (embedded contract): the WizardViewModel showing this control (set by WizardView).
    property WizardViewModel host: null
    readonly property string kind: step.vm ? step.vm.kind : ""

    objectName: "alarmConditionStep"
    spacing: Theme.spacingS

    component FieldLabel: Label {
        textFormat: Text.PlainText
        font: Theme.fontUiStrong
        color: Theme.text
    }

    component NumberField: TextField {
        Layout.preferredWidth: 180
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        selectByMouse: true
    }

    // Threshold: the band.
    GridLayout {
        Layout.fillWidth: true
        visible: step.kind === "threshold"
        columns: 3
        columnSpacing: Theme.spacingM
        rowSpacing: Theme.spacingS

        FieldLabel {
            text: qsTr("Lower limit")
        }

        NumberField {
            objectName: "alarmLow"
            text: step.vm ? step.vm.lowText : ""
            Accessible.name: qsTr("Lower limit")
            onTextEdited: if (step.vm) step.vm.setLowText(text)
        }

        Label {
            textFormat: Text.PlainText
            text: step.vm ? step.vm.unit : ""
            color: Theme.textMuted
        }

        FieldLabel {
            text: qsTr("Upper limit")
        }

        NumberField {
            objectName: "alarmHigh"
            text: step.vm ? step.vm.highText : ""
            Accessible.name: qsTr("Upper limit")
            onTextEdited: if (step.vm) step.vm.setHighText(text)
        }

        Label {
            textFormat: Text.PlainText
            text: step.vm ? step.vm.unit : ""
            color: Theme.textMuted
        }
    }

    // State: the trigger.
    FieldLabel {
        visible: step.kind === "state"
        text: qsTr("Active on")
    }

    ComboBox {
        id: modeBox

        objectName: "alarmMode"
        Layout.fillWidth: true
        Layout.maximumWidth: 420
        visible: step.kind === "state"
        model: step.vm ? step.vm.modes : []
        textRole: "text"
        valueRole: "value"
        currentIndex: step.vm ? modeBox.indexOfValue(step.vm.mode) : -1
        Accessible.name: qsTr("Active on")
        onActivated: if (step.vm) step.vm.setMode(modeBox.currentValue)
    }

    // Rate: the count.
    FieldLabel {
        visible: step.kind === "rate"
        text: qsTr("Count")
    }

    NumberField {
        objectName: "alarmCount"
        visible: step.kind === "rate"
        text: step.vm ? step.vm.highText : ""
        Accessible.name: qsTr("Count")
        onTextEdited: if (step.vm) step.vm.setHighText(text)
    }

    Label {
        objectName: "alarmConditionHint"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        text: step.vm ? step.vm.conditionHint : ""
        font: Theme.fontUiSmall
        color: Theme.textMuted
        wrapMode: Text.Wrap
    }

    // The hold time (every kind).
    FieldLabel {
        Layout.topMargin: Theme.spacingS
        visible: step.kind !== ""
        text: step.vm ? step.vm.dwellLabel : ""
    }

    RowLayout {
        visible: step.kind !== ""
        spacing: Theme.spacingM

        NumberField {
            objectName: "alarmDwell"
            text: step.vm ? step.vm.dwellText : ""
            Accessible.name: step.vm ? step.vm.dwellLabel : ""
            onTextEdited: if (step.vm) step.vm.setDwellText(text)
        }

        Label {
            textFormat: Text.PlainText
            text: qsTr("s")
            color: Theme.textMuted
        }
    }

    Label {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: step.kind !== ""
        text: step.vm ? step.vm.dwellHint : ""
        font: Theme.fontUiSmall
        color: Theme.textMuted
        wrapMode: Text.Wrap
    }

    Label {
        objectName: "alarmError"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        text: step.vm ? step.vm.errorText : ""
        color: Theme.error
        wrapMode: Text.Wrap
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
