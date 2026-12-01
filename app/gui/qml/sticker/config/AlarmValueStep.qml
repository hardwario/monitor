// The Embedded step "sticker-alarm-value" of the STICKER alarm wizard (plan 0042 step 5,
// ADR-0411, ADR-0456): which value of the chosen sensor the alarm watches (only the values an
// alarm can watch) and its alarm type. Bound to StickerAlarmWizard (`vm`); presentation only.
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
    readonly property bool hasValues: step.vm !== null && step.vm.channels.length > 0

    objectName: "alarmValueStep"
    spacing: Theme.spacingS

    Label {
        textFormat: Text.PlainText
        text: qsTr("Measured value")
        font: Theme.fontUiStrong
        color: Theme.text
        visible: step.hasValues
    }

    ComboBox {
        id: valueBox

        objectName: "alarmValue"
        Layout.fillWidth: true
        Layout.maximumWidth: 420
        visible: step.hasValues
        model: step.vm ? step.vm.channels : []
        textRole: "text"
        valueRole: "value"
        currentIndex: step.vm ? valueBox.indexOfValue(step.vm.channel) : -1
        Accessible.name: qsTr("Measured value")
        onActivated: if (step.vm) step.vm.setChannel(valueBox.currentValue)
    }

    Label {
        objectName: "alarmKind"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: step.hasValues
        text: step.vm ? step.vm.kindText : ""
        font: Theme.fontUiSmall
        color: Theme.textMuted
        wrapMode: Text.Wrap
    }

    Label {
        objectName: "alarmNoValues"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: step.vm !== null && !step.hasValues
        text: qsTr("This sensor has no value an alarm can watch.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
    }
}
