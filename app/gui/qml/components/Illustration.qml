// A wizard illustration slot (ADR-0076): app/gui/assets/wizard/<slot>[-dark].svg, or the picture
// rendered from the CAD model <slot>[-dark].png when it exists (plan 0074, ADR-0498), 16:9 at
// 480 × 270 logical px, scaled down to fit; no text in images (the caption is a separate text). A slot
// without a dark variant uses the light one on a `surface` background; an unknown slot shows the
// placeholder. ADR-0489: the translatable labels of a drawing (board name, header names, pin 1,
// "Connect here"; <slot>.labels.json) are drawn over the image, placed at fractions of the painted
// drawing and scaled with it; the label of the step's connector is in the accent colour.
pragma ComponentBehavior: Bound

import QtQuick
import HardwarioMonitor

Rectangle {
    id: illustration

    property string slot: ""
    property string caption: ""
    readonly property url source: AppViewModel.globalWizard.illustrationUrl(illustration.slot, Theme.dark)
    // AppViewModel.language: re-read (translated again) after a language switch.
    readonly property var labels: AppViewModel.language !== undefined ? AppViewModel.globalWizard.illustrationLabels(illustration.slot) : []

    implicitWidth: 480
    implicitHeight: 270
    color: Theme.surface
    radius: Theme.radiusM
    Accessible.role: Accessible.Graphic
    Accessible.name: illustration.caption

    Image {
        id: image

        objectName: "illustrationImage"
        anchors.fill: parent
        anchors.margins: Theme.spacingS
        source: illustration.source
        // An SVG is rendered at 480 x 270 (Qt scales it by the device pixel ratio); a PNG keeps its
        // own resolution (960 x 540, ADR-0498), so it stays sharp at a device pixel ratio of 2
        // (a raster sourceSize would decode it at 480 x 270). undefined resets the property.
        sourceSize: String(illustration.source).endsWith(".svg") ? Qt.size(480, 270) : undefined
        fillMode: Image.PreserveAspectFit
        asynchronous: false

        // The drawing's scale (1 at 480 px) and its painted rectangle inside the image item.
        readonly property real drawingScale: image.paintedWidth / 480
        readonly property real drawingX: (image.width - image.paintedWidth) / 2
        readonly property real drawingY: (image.height - image.paintedHeight) / 2

        Repeater {
            model: illustration.labels

            delegate: Rectangle {
                id: label

                required property var modelData

                objectName: "illustrationLabel_" + label.modelData.id
                visible: image.status === Image.Ready
                x: image.drawingX + label.modelData.x * image.paintedWidth - label.width / 2
                y: image.drawingY + label.modelData.y * image.paintedHeight - label.height / 2
                width: labelText.implicitWidth + 2 * Math.max(2, Math.round(Theme.spacingXs * image.drawingScale))
                height: labelText.implicitHeight
                radius: Theme.radiusS
                color: Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.9)

                Text {
                    id: labelText

                    objectName: "illustrationLabelText"
                    anchors.centerIn: parent
                    text: label.modelData.text
                    textFormat: Text.PlainText
                    font.family: Theme.fontUiFamily
                    font.weight: label.modelData.highlight ? Font.DemiBold : Font.Normal
                    // Theme.fontUiSmall at full size, smaller with the drawing, never below 3/4 of it.
                    font.pixelSize: Math.round(Theme.fontUiSmall.pixelSize * Math.max(0.75, Math.min(1, image.drawingScale)))
                    color: label.modelData.highlight ? Theme.accent : Theme.textMuted
                }
            }
        }
    }
}
