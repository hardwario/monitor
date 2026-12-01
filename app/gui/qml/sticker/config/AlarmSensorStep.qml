// The Embedded step "sticker-alarm-sensor" of the STICKER alarm wizard (plan 0042 step 5,
// ADR-0411, ADR-0456): which sensor the alarm watches (the built-in sensors or a typed 1-Wire
// slot). Bound to StickerAlarmWizard (`vm`); presentation only.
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

    objectName: "alarmSensorStep"
    spacing: Theme.spacingS

    Label {
        textFormat: Text.PlainText
        text: qsTr("Sensor")
        font: Theme.fontUiStrong
        color: Theme.text
    }

    ComboBox {
        id: sensorBox

        objectName: "alarmSensor"
        Layout.fillWidth: true
        Layout.maximumWidth: 420
        model: step.vm ? step.vm.sensorOptions : []
        textRole: "text"
        valueRole: "value"
        currentIndex: step.vm ? sensorBox.indexOfValue(step.vm.sensorSlot) : -1
        Accessible.name: qsTr("Sensor")
        onActivated: if (step.vm) step.vm.setSensorSlot(sensorBox.currentValue)
    }

    WarningBanner {
        objectName: "alarmStale"
        Layout.fillWidth: true
        visible: step.vm !== null && step.vm.staleText !== ""
        text: step.vm ? step.vm.staleText : ""
    }
}
