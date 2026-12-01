// Device tab strip (ADR-0043): state dot + "CHESTER app · 683012345" + close ×, "+" at the end
// (Ctrl+T; disabled at 8 tabs with a tooltip). Middle-click closes a tab. Amended by 0021
// (ADR-0172): while open, the Settings tab (gear icon, "Settings", no state dot) follows the
// device tabs. Plan 0052 (ADR-0386): a tab with an open wizard shows a small wizard badge (tooltip
// and accessible name: "Wizard: <title>").
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Rectangle {
    id: bar

    implicitHeight: Theme.tabHeight
    color: Theme.surface
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Device tabs")

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingS
        anchors.rightMargin: Theme.spacingS
        spacing: 2

        Repeater {
            model: AppViewModel.tabs

            delegate: AbstractButton {
                id: tabButton

                required property int index
                required property DeviceTabViewModel tab
                required property string title
                required property string tabKind
                required property string globalPage
                // Plan 0043: every global row (Settings, STICKER templates) looks like Settings.
                readonly property bool settingsTab: tabButton.tabKind !== "device"
                readonly property bool selected: tabButton.index === AppViewModel.currentTab
                // Plan 0052: "Wizard: <title>" while the tab has a wizard open, else "".
                readonly property string wizardText: !tabButton.settingsTab && tabButton.stableTab !== null
                                                     && tabButton.stableTab.wizard.open
                                                     ? qsTr("Wizard: %1").arg(tabButton.stableTab.wizard.title) : ""
                // The model clears `tab` when the row is removed; keep the last one until the
                // delegate is destroyed.
                property DeviceTabViewModel stableTab: null

                Binding on stableTab {
                    value: tabButton.tab
                    when: tabButton.tab !== null
                    restoreMode: Binding.RestoreNone
                }

                objectName: tabButton.tabKind === "settings" ? "settingsTab"
                            : tabButton.settingsTab ? "globalTab_" + tabButton.globalPage : "deviceTab"
                Layout.alignment: Qt.AlignBottom
                Layout.fillWidth: true
                Layout.minimumWidth: 96
                Layout.maximumWidth: 260
                implicitHeight: tabButton.selected ? 31 : 30
                leftPadding: Theme.spacingS + 2
                rightPadding: Theme.spacingXs
                focusPolicy: Qt.StrongFocus
                checkable: false
                Accessible.role: Accessible.PageTab
                Accessible.name: tabButton.settingsTab ? tabButton.title
                                 : tabButton.title + ", " + (tabButton.stableTab ? tabButton.stableTab.connection.stateText : "")
                                   + (tabButton.wizardText !== "" ? ", " + tabButton.wizardText : "")
                Accessible.selected: tabButton.selected
                onClicked: AppViewModel.currentTab = tabButton.index

                TapHandler {
                    acceptedButtons: Qt.MiddleButton
                    onTapped: AppViewModel.closeTab(tabButton.index)
                }

                background: Rectangle {
                    color: tabButton.selected ? Theme.bg : (tabButton.hovered ? Theme.bg : "transparent")
                    opacity: tabButton.selected || tabButton.hovered ? 1 : 0
                    radius: Theme.radiusM
                    border.color: tabButton.selected ? Theme.border : "transparent"

                    // Hides the bottom border and the lower corners of the selected tab.
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 1
                        anchors.rightMargin: 1
                        height: Theme.radiusM + 1
                        color: parent.color
                    }

                    FocusRing {
                        control: tabButton
                    }
                }

                contentItem: RowLayout {
                    spacing: Theme.spacingS

                    StateDot {
                        visible: !tabButton.settingsTab
                        kind: !tabButton.stableTab || tabButton.stableTab.state === DeviceTabViewModel.ChoosingDevice
                              ? "idle" : tabButton.stableTab.connection.stateKind
                    }

                    // Plan 0012 (ADR-0081): a Bluetooth tab.
                    Icon {
                        objectName: "tabBluetooth"
                        visible: !tabButton.settingsTab && tabButton.stableTab !== null
                                 && tabButton.stableTab.transport === "ble"
                                 && tabButton.stableTab.state !== DeviceTabViewModel.ChoosingDevice
                        symbol: "bluetooth"
                        size: 16
                        color: tabButton.selected ? Theme.text : Theme.textMuted
                    }

                    // Plan 0052 (ADR-0386): the tab's wizard is open.
                    Icon {
                        objectName: "tabWizardBadge"
                        visible: tabButton.wizardText !== ""
                        symbol: "info"
                        size: 16
                        color: Theme.accent

                        HoverHandler {
                            id: wizardHover
                        }

                        HToolTip {
                            visible: wizardHover.hovered
                            text: tabButton.wizardText
                        }
                    }

                    Icon {
                        visible: tabButton.settingsTab
                        symbol: tabButton.tabKind === "settings" ? "settings" : AppViewModel.pages.icon(tabButton.globalPage)
                        size: 16
                        color: tabButton.selected ? Theme.text : Theme.textMuted
                    }

                    Label {
                        textFormat: Text.PlainText
                        objectName: "tabTitle"
                        Layout.fillWidth: true
                        text: tabButton.title
                        font: tabButton.selected ? Theme.fontUiStrong : Theme.fontUi
                        color: tabButton.selected ? Theme.text : Theme.textMuted
                        elide: Text.ElideRight
                    }

                    // Plan 0014 (ADR-0244): a tab an AI assistant opened.
                    Rectangle {
                        objectName: "tabAiBadge"
                        visible: !tabButton.settingsTab && tabButton.stableTab !== null
                                 && tabButton.stableTab.openedBy !== ""
                        implicitWidth: aiLabel.implicitWidth + 2 * Theme.spacingXs
                        implicitHeight: aiLabel.implicitHeight
                        radius: Theme.radiusM
                        color: Theme.accentSoft
                        Accessible.role: Accessible.StaticText
                        Accessible.name: aiTip.text

                        Label {
                            id: aiLabel

                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            text: qsTr("AI")
                            font: Theme.fontUiSmall
                            color: Theme.accent
                        }

                        HoverHandler {
                            id: aiHover
                        }

                        HToolTip {
                            id: aiTip

                            visible: aiHover.hovered
                            text: tabButton.stableTab !== null ? qsTr("Opened by %1").arg(tabButton.stableTab.openedBy) : ""
                        }
                    }

                    HToolButton {
                        objectName: "tabClose"
                        implicitWidth: 22
                        implicitHeight: 22
                        padding: 2
                        iconName: "close"
                        icon.width: 16
                        icon.height: 16
                        iconColor: Theme.textMuted
                        text: qsTr("Close tab")
                        shortcutId: tabButton.selected ? "tab.close" : ""
                        display: AbstractButton.IconOnly
                        focusPolicy: Qt.NoFocus
                        onClicked: AppViewModel.closeTab(tabButton.index)
                    }
                }
            }
        }

        // A wrapper for the tooltip of the disabled "+" (a disabled control gets no hover events).
        Item {
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: addButton.implicitWidth
            implicitHeight: addButton.implicitHeight

            HToolButton {
                id: addButton

                objectName: "tabAdd"
                iconName: "add"
                iconColor: Theme.textMuted
                enabled: AppViewModel.tabs.canAdd
                text: qsTr("New device")
                shortcutId: "tab.new"
                display: AbstractButton.IconOnly
                onClicked: AppViewModel.newTab()
                Accessible.description: addButton.enabled ? "" : addLimitTip.text
            }

            HoverHandler {
                id: addHover
            }

            HToolTip {
                id: addLimitTip

                objectName: "tabLimitToolTip"
                visible: !addButton.enabled && addHover.hovered
                text: qsTr("At most %1 devices can be open.").arg(AppViewModel.maxTabs)
            }
        }

        Item {
            Layout.fillWidth: true
        }
    }
}
