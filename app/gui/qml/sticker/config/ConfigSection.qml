// A section of the STICKER Configuration page (plan 0042 step 5): a card with the rows of a
// StickerConfigSectionModel (schema-driven: a switch, a choice or a text field per setting, the
// read value next to a changed one, the validation error under an invalid one; a LoRaWAN key masked
// until [Show]) and the section's own content below the rows (History, Alarms). Plan 0068: with
// `selectable` (the Batch tool's blank form) each row has a tick - a filled-in setting is ticked
// and can be unticked. Presentation only.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Rectangle {
    id: section

    required property StickerConfigSectionModel rows
    property bool editable: false
    property bool selectable: false
    default property alias extra: extraColumn.data

    implicitHeight: column.implicitHeight + 2 * Theme.spacingL
    color: Theme.bg
    radius: Theme.radiusM
    border.color: Theme.border

    ColumnLayout {
        id: column

        anchors.fill: parent
        anchors.margins: Theme.spacingL
        spacing: Theme.spacingM

        Label {
            textFormat: Text.PlainText
            text: section.rows ? section.rows.title : ""
            font: Theme.fontTitle
            color: Theme.text
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }

        Repeater {
            model: section.rows

            delegate: RowLayout {
                id: row

                required property int index
                required property string key
                required property string label
                required property string editor
                required property var value
                required property string readValue
                required property bool changed
                required property bool valid
                required property string error
                required property var options
                required property string unit
                required property string hint
                required property bool secret
                required property bool revealed
                required property bool selected

                objectName: "configRow_" + row.key
                Layout.fillWidth: true
                spacing: Theme.spacingM

                // Plan 0068: the setting is written in the batch (ticked when filled in).
                CheckBox {
                    objectName: "configSelected_" + row.key
                    visible: section.selectable
                    Layout.alignment: Qt.AlignTop
                    checked: row.selected
                    enabled: section.editable && (row.selected || row.editor === "bool" || row.editor === "enum")
                    Accessible.name: qsTr("Change %1").arg(row.label)
                    onToggled: section.rows.setSelected(row.index, checked)
                }

                // The changed-field highlight.
                Rectangle {
                    Layout.fillHeight: true
                    implicitWidth: 3
                    radius: 1
                    color: !row.valid ? Theme.error : row.changed ? Theme.accent : "transparent"
                }

                ColumnLayout {
                    Layout.preferredWidth: 240
                    Layout.alignment: Qt.AlignTop
                    spacing: 2

                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: row.label
                        font: row.changed ? Theme.fontUiStrong : Theme.fontUi
                        color: Theme.text
                        wrapMode: Text.Wrap
                    }

                    Label {
                        objectName: "configRead_" + row.key
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: row.changed && row.readValue !== ""
                        text: qsTr("On the device: %1").arg(row.readValue)
                        font: Theme.fontUiSmall
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    RowLayout {
                        spacing: Theme.spacingS

                        Switch {
                            objectName: "configSwitch_" + row.key
                            visible: row.editor === "bool"
                            enabled: section.editable
                            checked: row.editor === "bool" && row.value === true
                            Accessible.name: row.label
                            onToggled: section.rows.setValue(row.index, checked)
                        }

                        ComboBox {
                            id: choice

                            objectName: "configChoice_" + row.key
                            visible: row.editor === "enum" || row.editor === "sensorType"
                            enabled: section.editable
                            Layout.preferredWidth: 260
                            model: choice.visible ? row.options : []
                            textRole: "text"
                            valueRole: "value"
                            currentIndex: choice.visible ? choice.indexOfValue(row.value) : -1
                            Accessible.name: row.label
                            onActivated: section.rows.setValue(row.index, choice.currentValue)
                        }

                        TextField {
                            id: field

                            objectName: "configField_" + row.key
                            visible: row.editor === "number" || row.editor === "hex"
                            enabled: section.editable
                            readOnly: row.secret && !row.revealed
                            Layout.preferredWidth: row.editor === "hex" ? 300 : 140
                            font: row.editor === "hex" ? Theme.fontMono : Theme.fontUi
                            text: field.visible ? row.value : ""
                            placeholderText: row.hint
                            selectByMouse: true
                            Accessible.name: row.label
                            onTextEdited: section.rows.setValue(row.index, field.text)
                        }

                        Label {
                            textFormat: Text.PlainText
                            visible: row.unit !== "" && field.visible
                            text: row.unit
                            color: Theme.textMuted
                        }

                        HButton {
                            objectName: "configReveal_" + row.key
                            visible: row.secret
                            kind: "ghost"
                            text: row.revealed ? qsTr("Hide") : qsTr("Show")
                            Accessible.description: qsTr("Shows the key on this page")
                            onClicked: section.rows.reveal(row.index, !row.revealed)
                        }
                    }

                    Label {
                        objectName: "configError_" + row.key
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: !row.valid
                        text: row.error
                        font: Theme.fontUiSmall
                        color: Theme.error
                        wrapMode: Text.Wrap
                    }
                }
            }
        }

        ColumnLayout {
            id: extraColumn

            Layout.fillWidth: true
            spacing: Theme.spacingS
        }
    }
}
