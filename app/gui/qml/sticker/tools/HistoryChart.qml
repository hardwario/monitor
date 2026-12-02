// One chart of the STICKER history (plan/features/0043-sticker-nfc-gui-tools.md step 5): a line
// through the points of one column, drawn with QtQuick Shapes (no QtCharts, ADR-0002). The points
// come scaled to 0..1 from StickerHistorySeriesModel (≤ 500); this item only maps them to its size.
// The minimum and maximum label the vertical axis, the first and last time the horizontal one.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import HardwarioMonitor

Rectangle {
    id: chart

    required property string title
    required property var points
    required property string minText
    required property string maxText
    required property string lastText
    required property string fromText
    required property string toText

    implicitHeight: column.implicitHeight + 2 * Theme.spacingL
    color: Theme.bg
    radius: Theme.radiusM
    border.color: Theme.border
    Accessible.role: Accessible.Chart
    Accessible.name: qsTr("%1: from %2 to %3, last %4").arg(chart.title).arg(chart.minText).arg(chart.maxText).arg(chart.lastText)

    ColumnLayout {
        id: column

        anchors.fill: parent
        anchors.margins: Theme.spacingL
        spacing: Theme.spacingS

        RowLayout {
            Layout.fillWidth: true

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: chart.title
                font: Theme.fontUiStrong
                color: Theme.text
                elide: Text.ElideRight
            }

            Label {
                textFormat: Text.PlainText
                text: qsTr("Last: %1").arg(chart.lastText)
                color: Theme.textMuted
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            ColumnLayout {
                Layout.fillHeight: true

                Label {
                    textFormat: Text.PlainText
                    text: chart.maxText
                    font: Theme.fontUiSmall
                    color: Theme.textMuted
                }

                Item {
                    Layout.fillHeight: true
                }

                Label {
                    textFormat: Text.PlainText
                    text: chart.minText
                    font: Theme.fontUiSmall
                    color: Theme.textMuted
                }
            }

            Item {
                id: plot

                Layout.fillWidth: true
                implicitHeight: 120

                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.color: Theme.border
                }

                Shape {
                    anchors.fill: parent

                    ShapePath {
                        strokeColor: Theme.accent
                        strokeWidth: 1.5
                        fillColor: "transparent"
                        joinStyle: ShapePath.RoundJoin

                        PathPolyline {
                            path: {
                                const w = plot.width;
                                const h = plot.height;
                                const out = [];
                                const points = chart.points ?? [];
                                for (let i = 0; i < points.length; ++i)
                                    out.push(Qt.point(points[i].x * w, (1 - points[i].y) * h));
                                return out;
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: chart.fromText
                font: Theme.fontUiSmall
                color: Theme.textMuted
            }

            Label {
                textFormat: Text.PlainText
                text: chart.toText
                font: Theme.fontUiSmall
                color: Theme.textMuted
            }
        }
    }
}
