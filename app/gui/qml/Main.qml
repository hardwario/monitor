// Main window of HARDWARIO Monitor (ADR-0043, ADR-0061): device tab strip on top, per tab the
// rail, the device bar and the page area; the Settings tab (0021, ADR-0172) shows the Settings page
// over the full width (no rail, no device bar). Presentation only (ADR-0003): all data and actions come from AppViewModel.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import HardwarioMonitor

ApplicationWindow {
    id: window

    // The toast column (in the overlay layer, plan 0028 D21; tests find it here).
    readonly property Item toastLayer: toastColumn
    // Plan 0014: the MCP consent prompt window (tests find it here).
    readonly property Window consentWindow: consentPrompt

    objectName: "mainWindow"
    width: 1280
    height: 800
    minimumWidth: 960
    minimumHeight: 600
    visible: true
    title: qsTr("HARDWARIO Monitor")
    color: Theme.bg
    font: Theme.fontUi
    Material.theme: Theme.dark ? Material.Dark : Material.Light
    Material.accent: Theme.accent
    Material.primary: Theme.accent
    Material.background: Theme.bg
    Material.foreground: Theme.text
    onClosing: close => close.accepted = AppViewModel.canQuit()

    Binding {
        target: AppViewModel
        property: "windowWidth"
        value: window.width
    }

    Connections {
        target: AppViewModel

        function onQuitConfirmationNeeded(text: string) {
            quitDialog.body = text;
            quitDialog.open();
        }

        function onCloseConfirmationNeeded(tab: DeviceTabViewModel, text: string) {
            closeDialog.tab = tab;
            closeDialog.body = text;
            closeDialog.open();
        }

        function onDiscardConfirmationNeeded(tab: DeviceTabViewModel, text: string) {
            discardCloseDialog.tab = tab;
            discardCloseDialog.body = text;
            discardCloseDialog.open();
        }

        function onQuitDiscardConfirmationNeeded(text: string) {
            quitDiscardDialog.body = text;
            quitDiscardDialog.open();
        }
    }

    // Its own Connections (objectName): the Qt Quick tests switch it off to check [Discard] of
    // the quit question without ending the test run.
    Connections {
        objectName: "quitRequestedConnection"
        target: AppViewModel

        function onQuitRequested() {
            Qt.quit();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        DeviceTabBar {
            objectName: "deviceTabBar"
            Layout.fillWidth: true
        }

        // The shell banner area (plan 0015 B3, plan 0016 C2, plan 0078): the crash notice before
        // the update notice and the J-Link offer.
        CrashNoticeBanner {
            Layout.fillWidth: true
        }

        UpdateBanner {
            Layout.fillWidth: true
            visible: AppViewModel.update.bannerVisible && !AppViewModel.crashedLastRun
        }

        // Plan 0078 (ADR-0508, D19): the auto-detect offer while J-Link use is off; it waits for
        // an answer.
        JLinkOfferBanner {
            Layout.fillWidth: true
            visible: AppViewModel.jlinkUse.offer && !AppViewModel.crashedLastRun
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            NavRail {
                objectName: "navRail"
                Layout.fillHeight: true
                visible: AppViewModel.globalPage === ""
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                StackLayout {
                    objectName: "tabStack"
                    anchors.fill: parent
                    currentIndex: AppViewModel.currentTab
                    visible: AppViewModel.globalPage === ""

                    Repeater {
                        model: AppViewModel.tabs

                        // 0021 (ADR-0172): the Settings row has no device view (an empty slot
                        // keeps the indexes of the StackLayout).
                        delegate: Loader {
                            id: slot

                            required property DeviceTabViewModel tab
                            required property int index
                            required property string tabKind

                            active: slot.tabKind === "device"
                            sourceComponent: TabView {
                                tab: slot.tab
                                index: slot.index
                            }
                        }
                    }
                }

                Loader {
                    id: globalPageLoader

                    objectName: "globalPage"
                    anchors.fill: parent
                    // 0021 review F8: alive while the Settings tab is open (scroll position and
                    // half-typed fields survive switching tabs), shown while it is current.
                    active: AppViewModel.tabs.settingsOpen
                    // Plan 0052: hidden (no focus beneath) while a view covers it.
                    visible: AppViewModel.globalPage === "settings" && !settingsViewHost.shown
                    source: AppViewModel.pages.qml("settings")

                    Binding {
                        target: globalPageLoader.item
                        property: "vm"
                        value: AppViewModel.globalPageViewModel("settings")
                        when: globalPageLoader.status === Loader.Ready
                    }
                }

                // Plan 0043 (ADR-0457): the other global pages (STICKER templates), each alive
                // while its row is open, shown while it is current.
                Repeater {
                    model: AppViewModel.tabs.openGlobalPages.filter(id => id !== "settings")

                    delegate: Loader {
                        id: otherGlobalPage

                        required property string modelData

                        objectName: "globalPage_" + otherGlobalPage.modelData
                        anchors.fill: parent
                        visible: AppViewModel.globalPage === otherGlobalPage.modelData && !settingsViewHost.shown
                        source: AppViewModel.pages.qml(otherGlobalPage.modelData)

                        Binding {
                            target: otherGlobalPage.item
                            property: "vm"
                            value: AppViewModel.globalPageViewModel(otherGlobalPage.modelData)
                            when: otherGlobalPage.status === Loader.Ready
                        }
                    }
                }

                // Plan 0052 (ADR-0387): a content view or the global wizard over the Settings tab
                // (a device tab's own host is in its PageHost).
                ContentViewHost {
                    id: settingsViewHost

                    anchors.fill: parent
                    current: AppViewModel.globalPage !== ""
                    onClosed: {
                        const page = globalPageLoader.item as Item;
                        if (page)
                            page.forceActiveFocus(); // plan 0052: back to the page
                    }
                }
            }
        }
    }

    // Plan 0028 (D21, ADR-0202): in the overlay layer above the modal dialogs, so a copy shows its
    // toast also while a confirmation is open; never focusable and never takes input.
    Toast {
        id: toastColumn

        objectName: "toasts"
        parent: Overlay.overlay
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.spacingL + 2
        z: 1000
        enabled: false
    }

    // Plan 0052 (ADR-0386, ADR-0387): the wizards and the content views (report, J-Link firmware
    // update, join / share a support session, mode choice, keyboard shortcuts) are views of the page
    // area (PageHost, ContentViewHost), not dialogs.

    // Plan 0014 (ADR-0108): the MCP consent prompt, a window of its own.
    ConsentWindow {
        id: consentPrompt

        mainWindow: window
    }

    Shortcuts {}

    ConfirmDialog {
        id: closeDialog

        // The tab, not its index: tabs may move while the dialog is open (review S6). Null when
        // the tab is gone meanwhile.
        property DeviceTabViewModel tab: null

        objectName: "closeTabDialog"
        title: qsTr("Close the tab?")
        acceptText: qsTr("Cancel and close")
        rejectText: qsTr("Keep running")
        onAccepted: AppViewModel.closeTabObject(closeDialog.tab, true)
    }

    // Plan 0042 (ADR-0456): a tab with unsaved STICKER configuration changes (or an open alarm
    // wizard) asks before it closes.
    ConfirmDialog {
        id: discardCloseDialog

        property DeviceTabViewModel tab: null

        objectName: "discardCloseDialog"
        title: qsTr("Discard the changes?")
        acceptText: qsTr("Discard")
        rejectText: qsTr("Stay")
        onAccepted: AppViewModel.discardAndCloseTab(discardCloseDialog.tab)
    }

    ConfirmDialog {
        id: quitDialog

        objectName: "quitDialog"
        title: qsTr("Quit HARDWARIO Monitor?")
        acceptText: qsTr("Cancel and quit")
        rejectText: qsTr("Keep running")
        onAccepted: AppViewModel.cancelOperationsAndQuit()
    }

    // Plan 0042 (amendment 2026-12-01 point 8): quitting with unsaved STICKER configuration
    // changes (or an open alarm wizard) asks; [Stay] keeps the app and the form.
    ConfirmDialog {
        id: quitDiscardDialog

        objectName: "quitDiscardDialog"
        title: qsTr("Quit HARDWARIO Monitor?")
        acceptText: qsTr("Discard")
        rejectText: qsTr("Stay")
        onAccepted: AppViewModel.discardChangesAndQuit()
    }
}
