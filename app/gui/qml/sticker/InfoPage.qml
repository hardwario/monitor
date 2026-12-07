// The Info page of a STICKER tab (plan/features/0042-sticker-nfc-gui-core.md, "STICKER tab — Info"):
// the header card (name, serial, firmware, configuration version, claim state, status flags as
// chips, battery, last fault; [Read again]), the radio state card and the sensors card ([Measure
// now]). The values stay while the STICKER is away from the reader (read-only). Everything comes
// from StickerInfoViewModel; gets `tab` and `vm` from the PageHost (page contract, 0004).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HardwarioMonitor

Item {
    id: page

    property DeviceTabViewModel tab
    property StickerInfoViewModel vm
    // The last view model (the PageHost resets `vm` while a closed tab's page is torn down).
    property StickerInfoViewModel model: null
    property errorInfo noError // default-constructed: invalid (no error)

    Binding on model {
        value: page.vm
        when: page.vm !== null
        restoreMode: Binding.RestoreNone
    }

    objectName: "stickerInfoPage"

    component ValueRows: GridLayout {
        id: grid

        property var rows: []

        Layout.fillWidth: true
        columns: 2
        columnSpacing: Theme.spacingL
        rowSpacing: Theme.spacingXs

        Repeater {
            model: grid.rows

            delegate: Label {
                id: cell

                required property var modelData
                required property int index

                textFormat: Text.PlainText
                Layout.row: Math.floor(cell.index / 2)
                Layout.column: cell.index % 2
                Layout.fillWidth: cell.index % 2 === 1
                text: cell.modelData
                color: cell.index % 2 === 0 ? Theme.textMuted : Theme.text
                wrapMode: Text.Wrap
            }
        }
    }

    // [{label, value}] → [label, value, label, value, ...] for the grid.
    function flatten(rows: var): var {
        const cells = [];
        for (let i = 0; i < rows.length; ++i) {
            cells.push(rows[i].label);
            cells.push(rows[i].value);
        }
        return cells;
    }

    ScrollView {
        id: scroll

        anchors.fill: parent
        visible: page.model !== null
        contentWidth: availableWidth

        ColumnLayout {
            x: Theme.spacingXl
            width: Math.min(820, scroll.availableWidth - 2 * Theme.spacingXl)
            spacing: Theme.spacingL

            Item {
                implicitHeight: Theme.spacingS
            }

            // The STICKER left the reader: the values below are the last ones read.
            WarningBanner {
                objectName: "stickerAbsent"
                Layout.fillWidth: true
                visible: page.tab !== null && page.tab.sticker.state === StickerTabViewModel.Absent
                text: page.tab !== null ? page.tab.sticker.statusText : ""
            }

            ErrorPanel {
                objectName: "infoError"
                Layout.fillWidth: true
                error: page.model ? page.model.error : page.noError
                primaryAction: ErrorAction.Retry
                onActionTriggered: page.model.readAgain()
            }

            FlashCard {
                objectName: "infoHeaderCard"
                Layout.fillWidth: true
                title: page.tab !== null && page.tab.sticker.name !== "" ? page.tab.sticker.name : qsTr("STICKER")

                ValueRows {
                    objectName: "infoHeaderRows"
                    rows: page.model ? page.flatten(page.model.headerRows) : []
                }

                Flow {
                    objectName: "infoFlags"
                    Layout.fillWidth: true
                    visible: page.model !== null && page.model.flags.length > 0
                    spacing: Theme.spacingXs

                    Repeater {
                        model: page.model ? page.model.flags : []

                        delegate: Rectangle {
                            id: chip

                            required property var modelData

                            implicitWidth: chipLabel.implicitWidth + 2 * Theme.spacingS
                            implicitHeight: chipLabel.implicitHeight + Theme.spacingXs
                            radius: height / 2
                            color: chip.modelData.warning ? Theme.warningPanelBg : Theme.surface
                            border.color: Theme.border

                            Label {
                                id: chipLabel

                                textFormat: Text.PlainText
                                anchors.centerIn: parent
                                text: chip.modelData.text
                                font: Theme.fontUiSmall
                                color: Theme.text
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    BusyIndicator {
                        visible: page.model !== null && page.model.reading
                        running: visible && !AppViewModel.reducedMotion
                        implicitWidth: 20
                        implicitHeight: 20
                    }

                    // Plan 0058 (C4, D17): Connect via J-Link with STICKER preselected (a new tab).
                    HButton {
                        objectName: "infoUpdateOverJLink"
                        kind: "ghost"
                        text: qsTr("Update firmware over J-Link…")
                        enabled: page.tab !== null
                        onClicked: page.tab.updateStickerOverJLink()
                    }

                    // Plan 0068 D2: its row on the global page "Saved STICKERs".
                    HButton {
                        objectName: "infoShowSaved"
                        kind: "ghost"
                        text: qsTr("Show in Saved STICKERs")
                        enabled: page.tab !== null && page.tab.sticker !== null && page.tab.sticker.serialText !== ""
                        onClicked: {
                            const saved = AppViewModel.globalPageViewModel("sticker-saved") as SavedStickersViewModel;
                            AppViewModel.openGlobalPage("sticker-saved");
                            saved.showSerial(page.tab.sticker.serialText);
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                    }

                    HButton {
                        objectName: "infoReadAgain"
                        enabled: page.model !== null && page.model.canRead
                        text: qsTr("Read again")
                        onClicked: page.model.readAgain()
                    }
                }
            }

            FlashCard {
                objectName: "infoRadioCard"
                Layout.fillWidth: true
                title: qsTr("Radio")

                Label {
                    Layout.fillWidth: true
                    visible: page.model !== null && !page.model.hasRadio
                    text: qsTr("Not read yet.")
                    color: Theme.textMuted
                }

                ValueRows {
                    objectName: "infoRadioRows"
                    rows: page.model ? page.flatten(page.model.radioRows) : []
                }
            }

            FlashCard {
                objectName: "infoSensorsCard"
                Layout.fillWidth: true
                title: qsTr("Sensors")

                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: page.model !== null && page.model.measuredText !== ""
                          ? page.model.measuredText
                          : qsTr("Measure now reads every sensor and also transmits the values over LoRaWAN.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }

                ValueRows {
                    objectName: "infoSensorRows"
                    rows: page.model ? page.flatten(page.model.sensorRows) : []
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacingS

                    BusyIndicator {
                        visible: page.model !== null && page.model.measuring
                        running: visible && !AppViewModel.reducedMotion
                        implicitWidth: 20
                        implicitHeight: 20
                    }

                    Item {
                        Layout.fillWidth: true
                    }

                    HButton {
                        objectName: "infoMeasureNow"
                        enabled: page.model !== null && page.model.canMeasure
                        text: qsTr("Measure now")
                        onClicked: page.model.measureNow()
                    }
                }
            }

            Item {
                implicitHeight: Theme.spacingS
            }
        }
    }
}
