// "J-Link Software is installed. Turn on J-Link support?" [Turn on] [Not now] [Don't ask again]
// (plan/features/0078, ADR-0508, D18, D19): a non-modal notice in the shell banner area, above the
// page area, while J-Link use is off and the watcher found J-Link Software or a SEGGER USB device.
// It waits for an answer (not a toast). [Turn on] turns J-Link on (the setup wizard opens at the
// J-Link Software step when it is not found, D9), [Not now] hides it until the next start, [Don't
// ask again] stores ui/offerJLink = false. Data and actions: AppViewModel.jlinkUse.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Rectangle {
    id: banner

    readonly property JLinkUseController vm: AppViewModel.jlinkUse

    objectName: "jlinkOfferBanner"
    implicitHeight: row.implicitHeight + 2 * Theme.spacingS
    color: Theme.accentSoft
    Accessible.role: Accessible.AlertMessage
    Accessible.name: banner.vm.offerText

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.border
    }

    RowLayout {
        id: row

        anchors.fill: parent
        anchors.topMargin: Theme.spacingS
        anchors.bottomMargin: Theme.spacingS
        anchors.leftMargin: Theme.spacingM
        anchors.rightMargin: Theme.spacingS
        spacing: Theme.spacingS

        Icon {
            symbol: "probe"
            color: Theme.accent
        }

        Label {
            textFormat: Text.PlainText
            objectName: "jlinkOfferText"
            Layout.fillWidth: true
            text: banner.vm.offerText
            color: Theme.text
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }

        HButton {
            objectName: "jlinkOfferTurnOn"
            kind: "primary"
            text: qsTr("Turn on")
            onClicked: banner.vm.acceptOffer()
        }

        HButton {
            objectName: "jlinkOfferNotNow"
            text: qsTr("Not now")
            onClicked: banner.vm.dismissOffer(false)
        }

        HButton {
            objectName: "jlinkOfferNever"
            kind: "ghost"
            text: qsTr("Don't ask again")
            onClicked: banner.vm.dismissOffer(true)
        }
    }
}
