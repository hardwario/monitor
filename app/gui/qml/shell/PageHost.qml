// The page area of a tab (page-extension contract, ADR-0059): the connection ErrorPanel and the
// warning banner on top, then the Choose device page or the current page. Each page root is
// loaded once on first use and gets the properties `tab` (DeviceTabViewModel) and `vm` (its view
// model). Plan 0052 (ADR-0386): while the tab's page is "wizard" the tab's WizardView replaces
// the whole page area (loaded while the wizard is open, so it keeps its scroll position while
// another page is shown). Plan 0042: a STICKER tab shows its error (StickerTabViewModel.error) and,
// for a STICKER that is not in the key file, the unknown-device view instead of its pages.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: host

    required property DeviceTabViewModel tab
    readonly property bool choosing: host.tab.state === DeviceTabViewModel.ChoosingDevice
    readonly property bool sticker: !host.choosing && host.tab.transport === "nfc"
    readonly property bool unknownSticker: host.sticker && host.tab.sticker.unknownDevice
    readonly property bool wizardShown: host.tab !== null && host.tab.wizard.open && host.tab.currentPage === "wizard"
    // Plan 0052: this tab's page area is the one shown now (for the content views and the global
    // wizard).
    readonly property bool current: host.tab !== null && host.tab === AppViewModel.currentTabViewModel
                                    && AppViewModel.globalPage === ""

    // Plan 0052: the focus goes back to the page when a view closes.
    function focusPage() {
        if (!host.current)
            return;
        if (host.choosing) {
            choosePage.forceActiveFocus();
            return;
        }
        for (let i = 0; i < pageRepeater.count; ++i) {
            const loader = pageRepeater.itemAt(i) as Loader;
            const page = loader ? loader.item as Item : null;
            if (loader && loader.visible && page) {
                page.forceActiveFocus();
                return;
            }
        }
    }

    onWizardShownChanged: if (!host.wizardShown) Qt.callLater(host.focusPage)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        // Plan 0052: hidden (no focus beneath) while a view replaces the page area.
        visible: !host.wizardShown && !viewHost.shown

        // Plan 0033 (ADR-0233, D8): the J-Link is on the LTE connector - a warning instead of the
        // console's error, with the LTE update and a retry (no automatic reconnect).
        Rectangle {
            objectName: "otherConnectorBanner"
            Layout.fillWidth: true
            visible: !host.choosing && host.tab.connection.otherConnector
            implicitHeight: otherConnectorRow.implicitHeight + 2 * Theme.spacingS
            color: Theme.warningPanelBg
            Accessible.role: Accessible.AlertMessage
            Accessible.name: host.tab.connection.otherConnectorText

            RowLayout {
                id: otherConnectorRow

                anchors.fill: parent
                anchors.topMargin: Theme.spacingS
                anchors.bottomMargin: Theme.spacingS
                anchors.leftMargin: Theme.spacingM
                anchors.rightMargin: Theme.spacingS
                spacing: Theme.spacingS

                Icon {
                    Layout.alignment: Qt.AlignTop
                    symbol: "warning"
                    color: Theme.warning
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "otherConnectorText"
                    Layout.fillWidth: true
                    text: host.tab.connection.otherConnectorText
                    color: Theme.text
                    wrapMode: Text.Wrap
                }

                HButton {
                    objectName: "updateLteButton"
                    visible: AppViewModel.launcher.canOpen("lte-update")
                    text: qsTr("Update LTE firmware…")
                    onClicked: host.tab.connection.updateLteFirmware()
                }

                HButton {
                    objectName: "otherConnectorRetry"
                    kind: "ghost"
                    text: qsTr("Retry")
                    onClicked: host.tab.connection.reconnect()
                }
            }
        }

        // Plan 0036 (ADR-0132, ADR-0246): outdated J-Link firmware - the tab disconnects and the
        // update dialog opens; [Not now] hides it for this probe until the app ends. Disabled
        // with the reason while an operation, an AI assistant or another update holds the probe.
        Rectangle {
            objectName: "probeFirmwareBanner"
            Layout.fillWidth: true
            visible: !host.choosing && host.tab.connection.firmwareOutdated
            implicitHeight: probeFirmwareRow.implicitHeight + 2 * Theme.spacingS
            color: Theme.warningPanelBg
            Accessible.role: Accessible.AlertMessage
            Accessible.name: host.tab.connection.firmwareOutdatedText

            RowLayout {
                id: probeFirmwareRow

                anchors.fill: parent
                anchors.topMargin: Theme.spacingS
                anchors.bottomMargin: Theme.spacingS
                anchors.leftMargin: Theme.spacingM
                anchors.rightMargin: Theme.spacingS
                spacing: Theme.spacingS

                Icon {
                    symbol: "warning"
                    color: Theme.warning
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "probeFirmwareText"
                    Layout.fillWidth: true
                    text: host.tab.connection.firmwareOutdatedText
                    color: Theme.text
                    wrapMode: Text.Wrap
                }

                Item {
                    implicitWidth: probeFirmwareUpdate.implicitWidth
                    implicitHeight: probeFirmwareUpdate.implicitHeight

                    HButton {
                        id: probeFirmwareUpdate

                        objectName: "probeFirmwareUpdate"
                        anchors.fill: parent
                        enabled: host.tab.connection.firmwareBlockedReason === ""
                        text: qsTr("Disconnect and update…")
                        Accessible.description: host.tab.connection.firmwareBlockedReason
                        onClicked: host.tab.connection.updateProbeFirmware()
                    }

                    HoverHandler {
                        id: probeFirmwareHover
                    }

                    HToolTip {
                        visible: probeFirmwareHover.hovered && host.tab.connection.firmwareBlockedReason !== ""
                        text: host.tab.connection.firmwareBlockedReason
                    }
                }

                HButton {
                    objectName: "probeFirmwareNotNow"
                    kind: "ghost"
                    text: qsTr("Not now")
                    onClicked: host.tab.connection.notNowProbeFirmware()
                }
            }
        }

        ErrorPanel {
            objectName: "connectionError"
            Layout.fillWidth: true
            Layout.margins: Theme.spacingM
            visible: !host.choosing && !host.sticker && host.tab.connection.error.valid && !host.tab.connection.otherConnector
            error: host.tab.connection.error
            compact: Window.window !== null && Window.window.height < 700
            secondaryActionText: host.tab.connection.secondaryActionText
            customActionText: host.tab.connection.customActionText
            note: host.tab.connection.pairingHelp
            onSecondaryActionTriggered: host.tab.connection.triggerSecondaryAction()
            onCustomActionTriggered: host.tab.connection.triggerCustomAction()
            onActionTriggered: action => action === ErrorAction.OpenSettings ? AppViewModel.openSettings(host.tab.connection.error.settingsSection)
                                                                               : host.tab.connection.triggerErrorAction(action)
        }

        // Plan 0042: why the STICKER could not be read (Retry reads it again).
        ErrorPanel {
            objectName: "stickerError"
            Layout.fillWidth: true
            Layout.margins: Theme.spacingM
            visible: host.sticker && host.tab.sticker.error.valid
            error: host.tab.sticker.error
            primaryAction: ErrorAction.Retry
            // Plan 0058 (C4): firmware 1.4 is updated over J-Link.
            customActionText: host.tab.sticker.errorActionText
            onCustomActionTriggered: host.tab.updateStickerOverJLink()
            compact: Window.window !== null && Window.window.height < 700
            onActionTriggered: action => action === ErrorAction.Dismiss ? host.tab.sticker.dismissError()
                                                                         : host.tab.sticker.readAgain()
        }

        WarningBanner {
            objectName: "connectionWarning"
            Layout.fillWidth: true
            visible: !host.choosing && !host.sticker && host.tab.connection.warning.valid
            text: host.tab.connection.warning.message
            details: host.tab.connection.warning
            onDismissed: host.tab.connection.dismissWarning()
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ChooseDevicePage {
                id: choosePage

                anchors.fill: parent
                visible: host.choosing
                tab: host.tab
                picker: host.tab.picker
                active: host.choosing && host.tab === AppViewModel.currentTabViewModel
                        && AppViewModel.globalPage === ""
            }

            // Plan 0042 (plan 0052: a view of the page area, not a dialog).
            Loader {
                objectName: "unknownStickerView"
                anchors.fill: parent
                active: host.unknownSticker
                visible: host.unknownSticker

                sourceComponent: UnknownStickerView {
                    sticker: host.tab.sticker
                }
            }

            Repeater {
                id: pageRepeater

                model: AppViewModel.pages

                delegate: Loader {
                    id: pageLoader

                    required property string pageId
                    required property bool isGlobal
                    required property url qmlUrl
                    readonly property bool current: !host.choosing && !pageLoader.isGlobal && !host.unknownSticker
                                                    && host.tab.currentPage === pageLoader.pageId

                    objectName: "page_" + pageLoader.pageId
                    anchors.fill: parent
                    // Loaded on first use and kept (the page keeps its state while hidden).
                    active: pageLoader.current || pageLoader.status === Loader.Ready
                    visible: pageLoader.current
                    source: pageLoader.isGlobal ? "" : pageLoader.qmlUrl

                    Binding {
                        target: pageLoader.item
                        property: "tab"
                        value: host.tab
                        when: pageLoader.status === Loader.Ready
                    }

                    Binding {
                        target: pageLoader.item
                        property: "vm"
                        value: host.tab.pageViewModel(pageLoader.pageId)
                        when: pageLoader.status === Loader.Ready
                    }
                }
            }
        }
    }

    // Plan 0052 (ADR-0386): the tab's wizard.
    Loader {
        id: wizardLoader

        objectName: "tabWizard"
        anchors.fill: parent
        active: host.tab !== null && host.tab.wizard.open
        visible: host.wizardShown && !viewHost.shown

        sourceComponent: WizardView {
            wizard: host.tab.wizard
        }
    }

    // Plan 0052 (ADR-0387): a content view or the global wizard over this page area.
    ContentViewHost {
        id: viewHost

        anchors.fill: parent
        current: host.current
        onClosed: Qt.callLater(host.focusPage)
    }
}
