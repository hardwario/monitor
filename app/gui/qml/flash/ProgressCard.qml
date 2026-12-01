// The running operation (ADR-0049): title, "Step 1 of 2" for LTE bundles, the PhaseStepper with the
// phases of OperationProgress::plannedPhases, bytes, percent, elapsed time and Cancel
// ("Cancelling…" until the operation ends), and the console note. Plan 0058 (ADR-0410): while a
// sleeping STICKER is waited for, what to do and the countdown ("Still trying for 42 s"), with
// Cancel.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

FlashCard {
    id: card

    required property FlashViewModel vm

    Label {
        textFormat: Text.PlainText
        objectName: "operationTitle"
        Layout.fillWidth: true
        text: card.vm ? card.vm.operationTitle : ""
        font: Theme.fontTitle
        color: Theme.text
        wrapMode: Text.Wrap
    }

    Label {
        textFormat: Text.PlainText
        objectName: "stepText"
        visible: card.vm ? card.vm.stepText !== "" : false
        text: card.vm ? card.vm.stepText : ""
        font: Theme.fontUiStrong
        color: Theme.textMuted
    }

    PhaseStepper {
        objectName: "phaseStepper"
        Layout.fillWidth: true
        phases: card.vm ? card.vm.phases : []
        progress: card.vm ? card.vm.progress : -1
        detailText: card.vm ? (card.vm.opState === FlashViewModel.Cancelling ? qsTr("Cancelling…") : card.vm.progressText) : ""
        cancelVisible: card.vm ? card.vm.cancelAvailable || card.vm.opState === FlashViewModel.Cancelling : false
        cancelEnabled: card.vm ? card.vm.cancelAvailable : false
        onCancelRequested: card.vm.cancel()
    }

    // Plan 0058: the wake window.
    RowLayout {
        objectName: "wakeWaiting"
        Layout.fillWidth: true
        visible: card.vm ? card.vm.waitingForWake : false
        spacing: Theme.spacingS

        Icon {
            Layout.alignment: Qt.AlignTop
            symbol: "warning"
            color: Theme.warning
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingXs

            Label {
                textFormat: Text.PlainText
                objectName: "wakeText"
                Layout.fillWidth: true
                text: card.vm ? card.vm.wakeText : ""
                font: Theme.fontUiStrong
                color: Theme.text
                wrapMode: Text.Wrap
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }

            Label {
                textFormat: Text.PlainText
                objectName: "wakeCountdown"
                Layout.fillWidth: true
                text: card.vm ? card.vm.wakeCountdownText : ""
                color: Theme.textMuted
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: card.vm ? card.vm.consoleNote !== "" : false
        spacing: Theme.spacingS

        Icon {
            Layout.alignment: Qt.AlignTop
            symbol: "info"
            color: Theme.textMuted
            size: 18
        }

        Label {
            textFormat: Text.PlainText
            objectName: "consoleNote"
            Layout.fillWidth: true
            text: card.vm ? card.vm.consoleNote : ""
            font: Theme.fontUiSmall
            color: Theme.textMuted
            wrapMode: Text.Wrap
        }
    }
}
