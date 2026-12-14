// The rail (ADR-0043, ADR-0061): the per-tab pages (Console, Flash, ...) with icon and label, a
// busy badge on the page that runs an operation; Settings (global pages) and Help (the Help menu,
// plan/features/0007) at the bottom; plan 0014: the MCP indicator above Settings.
// Below 1100 px window width it shows icons only, with the labels as tooltips.
// Plan 0012: a page the tab cannot use (Flash in a Bluetooth tab) is dimmed, its tooltip says why
// and a click shows the reason as a toast.
// Plan 0052 (ADR-0386): while the tab has a wizard open, the "Wizard" entry is the first item (its
// tooltip and accessible description are the wizard's title, busy while the wizard runs an
// operation); it shows the wizard view again. Usable also while the tab chooses a device.
// Plan 0042 (ADR-0348): only the pages of the tab's transport are listed (a STICKER tab: Info,
// Commands; the other transports: Console, Flash, ...).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Rectangle {
    id: rail

    readonly property DeviceTabViewModel tab: AppViewModel.currentTabViewModel
    readonly property bool compact: AppViewModel.railCompact

    implicitWidth: rail.compact ? Theme.railWidthCompact : Theme.railWidth
    color: Theme.surface
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Pages")

    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: 1
        color: Theme.border
    }

    component RailItem: AbstractButton {
        id: item

        property string iconName: ""
        property bool selected: false
        property bool busy: false
        property string shortcutId: ""
        property string unavailableReason: ""
        // Plan 0052: replaces the shortcut tooltip and the accessible description ("" = none).
        property string detail: ""

        objectName: "railItem"
        Layout.alignment: Qt.AlignHCenter
        implicitWidth: rail.compact ? 44 : 64
        implicitHeight: rail.compact ? 40 : Theme.railItemSize
        focusPolicy: Qt.StrongFocus
        Accessible.role: Accessible.Button
        Accessible.name: item.text
        Accessible.checked: item.selected
        Accessible.description: item.busy ? qsTr("Busy") : (item.detail !== "" ? item.detail : item.unavailableReason)
        HToolTip {
            visible: item.hovered
            text: item.unavailableReason !== "" ? item.text + " — " + item.unavailableReason
                                                : item.detail !== "" ? item.text + " — " + item.detail
                                                : AppViewModel.shortcuts.tooltip(item.text, item.shortcutId)
            delay: 400
        }

        background: Item {
            FocusRing {
                control: item
            }
        }

        contentItem: ColumnLayout {
            spacing: 2

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 40
                implicitHeight: 26
                radius: 13
                color: item.selected ? Theme.accentSoft : (item.hovered ? Theme.bg : "transparent")

                Icon {
                    anchors.centerIn: parent
                    symbol: item.iconName
                    color: item.selected ? Theme.accent : (item.enabled && item.unavailableReason === "" ? Theme.textMuted : Theme.border)
                }

                BusyIndicator {
                    objectName: "railBusy"
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: -4
                    width: 16
                    height: 16
                    visible: item.busy
                    running: item.busy && !AppViewModel.reducedMotion
                }
            }

            Label {
                textFormat: Text.PlainText
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: 64
                visible: !rail.compact
                text: item.text
                font: item.selected ? Theme.fontUiStrong : Theme.fontUiSmall
                color: item.selected ? Theme.text : Theme.textMuted
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: Theme.spacingS
        anchors.bottomMargin: Theme.spacingS
        spacing: Theme.spacingXs

        // Plan 0052 (ADR-0386): the tab's open wizard.
        RailItem {
            id: wizardItem

            objectName: "railWizard"
            visible: rail.tab !== null && rail.tab.wizard.open
            text: qsTr("Wizard")
            iconName: "info"
            detail: rail.tab !== null ? rail.tab.wizard.title : ""
            selected: wizardItem.visible && AppViewModel.globalPage === "" && rail.tab.currentPage === "wizard"
            busy: wizardItem.visible && rail.tab.busyPage !== "" && rail.tab.busyPage === rail.tab.wizard.wizardId
            onClicked: AppViewModel.showPage("wizard")
        }

        Repeater {
            model: AppViewModel.pages

            delegate: RailItem {
                id: pageItem

                required property string pageId
                required property string title
                required property bool isGlobal
                required iconName

                // The transport is read so that the binding follows it.
                visible: !pageItem.isGlobal && (rail.tab === null || (rail.tab.transport !== "" && rail.tab.jlinkAvailable !== undefined && rail.tab.pageAvailable(pageItem.pageId)))
                text: pageItem.title
                // ADR-0459: the hint follows the page's position in this tab's rail.
                shortcutId: rail.tab !== null && rail.tab.transport !== "" && rail.tab.jlinkAvailable !== undefined && rail.tab.pageNumber(pageItem.pageId) > 0
                            ? "page." + rail.tab.pageNumber(pageItem.pageId) : ""
                enabled: rail.tab !== null && rail.tab.state !== DeviceTabViewModel.ChoosingDevice
                // The transport is read so that the binding follows it.
                unavailableReason: rail.tab !== null && rail.tab.transport !== "" ? rail.tab.pageDisabledReason(pageItem.pageId) : ""
                selected: enabled && AppViewModel.globalPage === "" && rail.tab.currentPage === pageItem.pageId
                busy: rail.tab !== null && rail.tab.busyPage === pageItem.pageId
                onClicked: AppViewModel.showPage(pageItem.pageId)
            }
        }

        Item {
            Layout.fillHeight: true
        }

        // Plan 0014 (ADR-0105, ADR-0244): the MCP state above Settings (hidden while off).
        McpRailIndicator {}

        Repeater {
            model: AppViewModel.pages

            delegate: RailItem {
                id: globalItem

                required property string pageId
                required property string title
                required property bool isGlobal
                required iconName

                visible: globalItem.isGlobal
                text: globalItem.title
                shortcutId: globalItem.pageId === "settings" ? "settings.open" : ""
                selected: AppViewModel.globalPage === globalItem.pageId
                // 0021 (ADR-0172): opens the Settings tab (or switches to it).
                onClicked: AppViewModel.openGlobalPage(globalItem.pageId)
            }
        }

        RailItem {
            id: helpItem

            objectName: "railHelp"
            text: qsTr("Help")
            iconName: "help"
            shortcutId: "help.shortcuts"
            Accessible.role: Accessible.ButtonMenu
            // M4 (plan/features/0007): the Help menu; F1 / Ctrl+/ still open the overlay.
            onClicked: helpMenu.popup(helpItem, helpItem.width, 0)

            HelpMenu {
                id: helpMenu
            }
        }
    }
}
