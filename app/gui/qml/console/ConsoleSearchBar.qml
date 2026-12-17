// The search bar of a console view (ADR-0056, design system § 5): under the log, always visible,
// with a Search | Filter switch, the field with Aa / .* toggles, "3 / 128" ↑ ↓ × (Search), and the
// level chips D I W E H. One row that never wraps (ADR-0379): "Showing X of Y lines" (Filter) or
// "Filter: text" (Search) is a suffix inside the field, an active filter a small ✕ right of the
// level chips. When the row does not fit (ADR-0495, measured from the implicit widths) Aa / .* move
// into a ⋯ menu and the counts elide. The shell variant (`shellVariant`) has Search only.
// Both modes keep their own query in the model (findText / filterText).
// Keys in the field: Enter / Shift+Enter next / previous match; Esc clears the search and gives the
// focus back to the view (`escaped`), where a second Esc clears the filter.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Rectangle {
    id: bar

    required property ConsoleLineModel model
    property bool shellVariant: false
    property string mode: "search" // "search" | "filter"
    readonly property bool searchMode: bar.shellVariant || bar.mode === "search"
    readonly property string error: bar.searchMode ? bar.model.findError : bar.model.filterError
    readonly property bool caseOn: bar.searchMode ? bar.model.findCase : bar.model.filterCase
    readonly property bool regexOn: bar.searchMode ? bar.model.findRegex : bar.model.filterRegex

    // ADR-0495: the width left for the field box by the parts of the row that never shrink, and
    // the width the field box needs with Aa / .* and the counts in full. Both come from implicit
    // widths (not the window width or the language), so `compact` does not feed back into them.
    readonly property real fieldSpace: layout.width
        - (segmentBox.visible ? segmentBox.implicitWidth + layout.spacing : 0)
        - (searchButtons.visible ? searchButtons.implicitWidth + layout.spacing : 0)
        - (levelChips.visible ? levelChips.implicitWidth + layout.spacing : 0)
        - (clearFilterIcon.visible ? clearFilterIcon.implicitWidth + layout.spacing : 0)
    readonly property real fieldMargins: fieldRow.anchors.leftMargin + fieldRow.anchors.rightMargin
    readonly property real fullFieldWidth: bar.fieldMargins + field.Layout.minimumWidth
        + caseToggle.implicitWidth + regexToggle.implicitWidth + 2 * fieldRow.spacing
        + (matchCount.visible ? matchCount.implicitWidth + fieldRow.spacing : 0)
        + (searchError.visible ? Math.min(searchError.implicitWidth, bar.fieldSpace * 0.6) + fieldRow.spacing : 0)
        + (filterCount.visible ? Math.min(filterCount.implicitWidth, bar.fieldSpace * 0.6) + fieldRow.spacing : 0)
    // The field box in the compact form: the field, ⋯ and the counts elided to nothing.
    readonly property real compactFieldWidth: bar.fieldMargins + field.Layout.minimumWidth
        + optionsButton.implicitWidth + fieldRow.spacing
        + (matchCount.visible ? fieldRow.spacing : 0)
        + (searchError.visible ? fieldRow.spacing : 0)
        + (filterCount.visible ? fieldRow.spacing : 0)
    readonly property bool compact: bar.fieldSpace < Math.max(120, bar.fullFieldWidth)

    signal escaped

    // Shows the bar's field focused in `newMode`.
    function focusField(newMode: string) {
        bar.mode = bar.shellVariant ? "search" : newMode;
        field.forceActiveFocus();
        field.selectAll();
    }

    // ADR-0378: every console bottom bar has the same height.
    implicitHeight: Theme.toolbarHeight
    color: Theme.surface
    Accessible.role: Accessible.ToolBar
    Accessible.name: bar.shellVariant ? qsTr("Search in shell") : qsTr("Search and filter the log")

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Theme.border
    }

    component Segment: AbstractButton {
        id: segment

        checkable: true
        autoExclusive: true
        focusPolicy: Qt.StrongFocus
        implicitHeight: Theme.controlHeight - 6
        implicitWidth: segmentLabel.implicitWidth + 2 * Theme.spacingS
        Accessible.role: Accessible.RadioButton
        Accessible.name: segment.text
        Accessible.checked: segment.checked

        contentItem: Label {
            id: segmentLabel

            textFormat: Text.PlainText
            text: segment.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font: Theme.fontUiSmall
            color: segment.checked ? Theme.textOnAccentFill : Theme.text
        }

        background: Rectangle {
            radius: Theme.radiusS
            color: segment.checked ? Theme.accentFill : "transparent" // ADR-0367

            FocusRing {
                control: segment
                radiusOffset: Theme.radiusS
            }
        }
    }

    component Toggle: ToolButton {
        id: toggle

        property string description: ""

        checkable: true
        focusPolicy: Qt.StrongFocus
        implicitHeight: 24
        implicitWidth: Math.max(26, toggleLabel.implicitWidth + Theme.spacingS)
        padding: 0
        HToolTip {
            visible: toggle.hovered
            text: toggle.description
            delay: 600
        }
        Accessible.name: toggle.description

        contentItem: Label {
            id: toggleLabel

            textFormat: Text.PlainText
            text: toggle.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font: Theme.fontMonoSmall
            color: toggle.checked ? Theme.textOnAccentFill : Theme.textMuted
        }

        background: Rectangle {
            radius: Theme.radiusS
            color: toggle.checked ? Theme.accentFill : "transparent" // ADR-0367

            FocusRing {
                control: toggle
                radiusOffset: Theme.radiusS
            }
        }
    }

    component LevelChip: AbstractButton {
        id: chip

        required property int bit
        required property color tint
        property string description: ""

        checkable: true
        checked: (bar.model.levelMask & chip.bit) !== 0
        focusPolicy: Qt.StrongFocus
        implicitHeight: 24
        implicitWidth: 26
        HToolTip {
            visible: chip.hovered
            text: chip.description
            delay: 600
        }
        Accessible.role: Accessible.CheckBox
        Accessible.name: chip.description
        Accessible.checked: chip.checked
        onToggled: bar.model.levelMask = bar.model.levelMask ^ chip.bit

        contentItem: Label {
            textFormat: Text.PlainText
            text: chip.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font: Theme.fontUiStrong
            color: chip.checked ? chip.tint : Theme.textMuted
            opacity: chip.checked ? 1 : 0.6
        }

        background: Rectangle {
            radius: Theme.radiusS
            color: chip.checked ? Theme.bg : "transparent"
            border.width: 1
            border.color: chip.checked ? chip.tint : Theme.border

            FocusRing {
                control: chip
                radiusOffset: Theme.radiusS
            }
        }
    }

    // ADR-0379: one row that never wraps; the field takes the remaining width.
    RowLayout {
        id: layout

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.spacingS
        anchors.rightMargin: Theme.spacingS
        spacing: Theme.spacingS

        Rectangle {
            id: segmentBox

            visible: !bar.shellVariant
            implicitWidth: segments.implicitWidth + 4
            implicitHeight: Theme.controlHeight
            radius: Theme.radiusS
            color: Theme.bg
            border.color: Theme.border

            Row {
                id: segments

                anchors.centerIn: parent
                spacing: 2

                Segment {
                    objectName: "searchModeButton"
                    text: qsTr("Search")
                    checked: bar.mode === "search"
                    onClicked: bar.focusField("search")
                }

                Segment {
                    objectName: "filterModeButton"
                    text: qsTr("Filter")
                    checked: bar.mode === "filter"
                    onClicked: bar.focusField("filter")
                }
            }
        }

        Rectangle {
            id: fieldBox

            objectName: "searchFieldBox"
            Layout.fillWidth: true
            // ADR-0495: 120 px in the full form; the compact form fits the field and ⋯ only.
            Layout.minimumWidth: bar.compact ? bar.compactFieldWidth : 120
            implicitWidth: 300
            implicitHeight: Theme.controlHeight
            radius: Theme.radiusS
            color: Theme.bg
            border.width: field.activeFocus || bar.error !== "" ? 2 : 1
            border.color: bar.error !== "" ? Theme.error : field.activeFocus ? Theme.accent : Theme.border

            RowLayout {
                id: fieldRow

                anchors.fill: parent
                anchors.leftMargin: Theme.spacingS
                anchors.rightMargin: 3
                spacing: 2

                TextField {
                    id: field

                    objectName: "searchField"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 40
                    background: null
                    leftPadding: 0
                    rightPadding: 0
                    topPadding: 0
                    bottomPadding: 0
                    verticalAlignment: TextInput.AlignVCenter
                    font: Theme.fontUi
                    color: Theme.text
                    selectByMouse: true
                    text: bar.searchMode ? bar.model.findText : bar.model.filterText
                    Accessible.name: placeholder.text
                    Accessible.description: bar.error !== "" ? searchError.text : filterCount.visible ? filterCount.text : ""
                    // Own placeholder: Material's floats above the field.
                    Label {
                        id: placeholder

                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        visible: field.text === "" && !field.preeditText
                        text: bar.shellVariant ? qsTr("Search in shell")
                              : bar.searchMode ? qsTr("Search in log (Ctrl+F)")
                              : qsTr("Filter log lines (Ctrl+L)")
                        font: Theme.fontUi
                        color: Theme.textMuted
                        elide: Text.ElideRight
                    }

                    onTextEdited: {
                        if (bar.searchMode)
                            bar.model.findText = text;
                        else
                            bar.model.filterText = text;
                    }
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            if (event.modifiers & Qt.ShiftModifier)
                                bar.model.findPrevious();
                            else
                                bar.model.findNext();
                            event.accepted = true;
                        } else if (event.key === Qt.Key_Escape) {
                            if (bar.searchMode)
                                bar.model.findText = "";
                            bar.escaped();
                            event.accepted = true;
                        }
                    }
                }

                // ADR-0379: "3 / 128" is a muted suffix inside the field, too; ADR-0495: it elides
                // when the bar is narrow (the full text as tooltip and accessible name).
                Label {
                    id: matchCount

                    objectName: "matchCount"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: matchCount.implicitWidth
                    elide: Text.ElideRight
                    Accessible.name: matchCount.text
                    textFormat: Text.PlainText
                    visible: bar.searchMode && bar.model.findText !== "" && bar.error === ""
                    text: bar.model.currentMatch > 0
                          ? qsTr("%1 / %2").arg(Qt.locale().toString(bar.model.currentMatch)).arg(Qt.locale().toString(bar.model.matchCount))
                          : qsTr("%Ln matches", "", bar.model.matchCount)
                    font: Theme.fontUiSmall
                    color: Theme.textMuted

                    HoverHandler {
                        id: matchHover
                    }
                    HToolTip {
                        visible: matchHover.hovered && matchCount.truncated
                        text: matchCount.text
                        delay: 600
                    }
                }

                // ADR-0379: an invalid regular expression as a suffix inside the field (elided,
                // the full text as tooltip).
                Label {
                    id: searchError

                    objectName: "searchError"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: Math.min(searchError.implicitWidth, Math.max(0, fieldBox.width * 0.6))
                    visible: bar.error !== ""
                    text: qsTr("Invalid regular expression: %1").arg(bar.error)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font: Theme.fontUiSmall
                    color: Theme.error

                    HoverHandler {
                        id: errorHover
                    }
                    HToolTip {
                        visible: errorHover.hovered && searchError.truncated
                        text: searchError.text
                        delay: 600
                    }
                }

                // ADR-0379: "Showing X of Y lines" (Filter mode) or "Filter: text" (Search mode with
                // a text filter) as a muted suffix inside the field; 0021 (user decision
                // 2026-10-23): only for a filter changed from the default.
                Label {
                    id: filterCount

                    objectName: "filterCount"
                    // ADR-0495: shrinks and elides when the bar is narrow.
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: Math.min(filterCount.implicitWidth, Math.max(0, fieldBox.width * 0.6))
                    Accessible.name: filterCount.text
                    visible: bar.error === "" && !bar.shellVariant
                             && (bar.searchMode ? bar.model.filterText !== "" : bar.model.filterActive)
                    text: bar.searchMode
                          ? qsTr("Filter: %1").arg(bar.model.filterText)
                          : qsTr("Showing %1 of %2 lines").arg(Qt.locale().toString(bar.model.visibleLines)).arg(Qt.locale().toString(bar.model.totalLines))
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font: Theme.fontUiSmall
                    color: Theme.textMuted

                    HoverHandler {
                        id: countHover
                    }
                    HToolTip {
                        visible: countHover.hovered && filterCount.truncated
                        text: filterCount.text
                        delay: 600
                    }
                }

                Toggle {
                    id: caseToggle

                    objectName: "caseToggle"
                    visible: !bar.compact
                    text: "Aa"
                    description: qsTr("Match case")
                    checked: bar.caseOn
                    onToggled: {
                        if (bar.searchMode)
                            bar.model.findCase = checked;
                        else
                            bar.model.filterCase = checked;
                    }
                }

                Toggle {
                    id: regexToggle

                    objectName: "regexToggle"
                    visible: !bar.compact
                    text: ".*"
                    description: qsTr("Regular expression")
                    checked: bar.regexOn
                    onToggled: {
                        if (bar.searchMode)
                            bar.model.findRegex = checked;
                        else
                            bar.model.filterRegex = checked;
                    }
                }

                // ADR-0495: the compact form has Aa / .* in a ⋯ menu; the button is accented while
                // either option is on.
                HToolButton {
                    id: optionsButton

                    objectName: "searchOptionsButton"
                    visible: bar.compact
                    implicitWidth: 26
                    implicitHeight: 24
                    padding: 2
                    iconName: "more"
                    iconColor: bar.caseOn || bar.regexOn ? Theme.accent : Theme.textMuted
                    text: qsTr("Search options")
                    description: [bar.caseOn ? qsTr("Match case") : "", bar.regexOn ? qsTr("Regular expression") : ""]
                                     .filter(part => part !== "").join(", ")
                    display: AbstractButton.IconOnly
                    onClicked: optionsMenu.popup(optionsButton, 0, optionsButton.height)

                    Menu {
                        id: optionsMenu

                        objectName: "searchOptionsMenu"

                        MenuItem {
                            objectName: "caseMenuItem"
                            text: qsTr("Match case")
                            checkable: true
                            checked: bar.caseOn
                            onTriggered: {
                                if (bar.searchMode)
                                    bar.model.findCase = checked;
                                else
                                    bar.model.filterCase = checked;
                                checked = Qt.binding(() => bar.caseOn);
                            }
                        }

                        MenuItem {
                            objectName: "regexMenuItem"
                            text: qsTr("Regular expression")
                            checkable: true
                            checked: bar.regexOn
                            onTriggered: {
                                if (bar.searchMode)
                                    bar.model.findRegex = checked;
                                else
                                    bar.model.filterRegex = checked;
                                checked = Qt.binding(() => bar.regexOn);
                            }
                        }
                    }
                }
            }
        }

        // Search: "3 / 128", ↑ ↓, ×
        Row {
            id: searchButtons

            visible: bar.searchMode
            spacing: 2

            HToolButton {
                objectName: "previousMatch"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "up"
                text: qsTr("Previous match")
                shortcutId: "console.findPrevious"
                display: AbstractButton.IconOnly
                enabled: bar.model.matchCount > 0
                onClicked: bar.model.findPrevious()
            }

            HToolButton {
                objectName: "nextMatch"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "down"
                text: qsTr("Next match")
                shortcutId: "console.findNext"
                display: AbstractButton.IconOnly
                enabled: bar.model.matchCount > 0
                onClicked: bar.model.findNext()
            }

            HToolButton {
                objectName: "clearSearch"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "close"
                text: qsTr("Clear the search")
                display: AbstractButton.IconOnly
                visible: bar.model.findText !== ""
                onClicked: bar.model.findText = ""
            }
        }

        Row {
            id: levelChips

            visible: !bar.shellVariant
            spacing: Theme.spacingXs
            Accessible.role: Accessible.Grouping
            Accessible.name: qsTr("Log levels")

            LevelChip {
                objectName: "levelDebug"
                text: "D"
                bit: 1
                tint: Theme.logDebug
                description: qsTr("Debug")
            }

            LevelChip {
                objectName: "levelInfo"
                text: "I"
                bit: 2
                tint: Theme.text
                description: qsTr("Info")
            }

            LevelChip {
                objectName: "levelWarning"
                text: "W"
                bit: 4
                tint: Theme.warning
                description: qsTr("Warning")
            }

            LevelChip {
                objectName: "levelError"
                text: "E"
                bit: 8
                tint: Theme.error
                description: qsTr("Error")
            }

            // 0021 (ADR-0171): hexdump continuation lines, off by default.
            LevelChip {
                objectName: "levelHexdump"
                text: "H"
                bit: 16
                tint: Theme.textMuted
                description: qsTr("Show hexdump lines")
            }
        }

        // ADR-0379: the active filter (changed from the default) is a small ✕ right of the level
        // chips; its space is not reserved.
        HToolButton {
            id: clearFilterIcon

            objectName: "clearFilterIcon"
            visible: !bar.shellVariant && bar.model.filterActive
            iconName: "close"
            text: qsTr("Clear filter")
            display: AbstractButton.IconOnly
            onClicked: bar.model.clearFilter()
        }
    }
}
