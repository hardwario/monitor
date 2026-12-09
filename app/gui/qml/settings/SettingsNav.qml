// The section list left of the Settings column (plan 0073 S2, ADR-0487): one item per section of
// `sections` (SettingsViewModel.sections: only those the mode shows, plus one revealed by an error
// or a guide), the section at the top of the view highlighted (`currentIndex`, set by the page's
// scroll-spy). A click emits sectionClicked(); the page scrolls. Presentation only (ADR-0003).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Rectangle {
    id: nav

    property var sections: []
    property int currentIndex: -1

    signal sectionClicked(string sectionId)

    objectName: "settingsNav"
    implicitWidth: 184
    color: Theme.surface
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Settings sections")

    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: 1
        color: Theme.border
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.spacingS
        anchors.topMargin: Theme.spacingL
        spacing: 2

        Repeater {
            model: nav.sections

            delegate: AbstractButton {
                id: item

                required property var modelData
                required property int index
                readonly property bool selected: item.index === nav.currentIndex

                objectName: "settingsNavItem_" + item.modelData.sectionId
                Layout.fillWidth: true
                implicitHeight: Theme.controlHeight
                focusPolicy: Qt.StrongFocus
                text: item.modelData.title
                Accessible.role: Accessible.Button
                Accessible.name: item.text
                Accessible.checked: item.selected
                onClicked: nav.sectionClicked(item.modelData.sectionId)

                background: Rectangle {
                    radius: Theme.radiusM
                    color: item.selected ? Theme.accentSoft : (item.hovered ? Theme.bg : "transparent")

                    FocusRing {
                        control: item
                    }
                }

                contentItem: Label {
                    textFormat: Text.PlainText
                    leftPadding: Theme.spacingM
                    rightPadding: Theme.spacingS
                    verticalAlignment: Text.AlignVCenter
                    text: item.text
                    font: item.selected ? Theme.fontUiStrong : Theme.fontUi
                    color: item.selected ? Theme.accent : Theme.text
                    elide: Text.ElideRight
                }

                HToolTip {
                    visible: item.hovered && (item.contentItem as Label).truncated
                    text: item.text
                }
            }
        }
    }
}
