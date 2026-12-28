// A wizard illustration slot (ADR-0076): app/gui/assets/wizard/<slot>[-dark].svg, or the picture
// rendered from the CAD model <slot>[-dark].png when it exists (plan 0074, ADR-0498), 16:9 at
// 480 × 270 logical px, scaled down to fit; no text in images (the caption is a separate text). A slot
// without a dark variant uses the light one on a `surface` background; an unknown slot shows the
// placeholder. ADR-0489: the translatable labels of a drawing (board name, header names, pin 1,
// "Connect here"; <slot>.labels.json) are drawn over the image, placed at fractions of the painted
// drawing and scaled with it; the label of the step's connector is in the accent colour.
//
// Plan 0074 S4 (ADR-0496): a slot with a 3D model (WizardViewModel.hasModel, <slot>.view.json) shows
// the model (ModelView) in the same frame instead: drag rotates, pinch zooms, the wheel zooms with
// Ctrl or once the user has acted on the model and scrolls the page otherwise (ADR-0504), arrow keys
// and + / - when it has focus, double-click or [Reset view] return to the step's pose; the labels follow
// their 3D anchors (ModelView.labelPositions) and hide when the anchor faces away. Under the frame:
// "Drag to rotate" until the first drag in the session, and [Reset view]. The picture stays shown
// until the model view is drawable (known synchronously), so the fallback (software backend, load
// or render error: ModelView.failed()) never shows an empty frame; after a failure this
// illustration keeps showing pictures (one warning in the log). The ModelView exists only while
// the slot has a model, so the model is released when the wizard closes.
pragma ComponentBehavior: Bound

import QtQuick
import HardwarioMonitor

Item {
    id: illustration

    property string slot: ""
    property string caption: ""
    readonly property url source: AppViewModel.globalWizard.illustrationUrl(illustration.slot, Theme.dark)
    // AppViewModel.language: re-read (translated again) after a language switch.
    readonly property var labels: AppViewModel.language !== undefined ? AppViewModel.globalWizard.illustrationLabels(illustration.slot) : []
    // Plan 0074 S4: the 3D model of the slot, unless a model view of this illustration failed.
    readonly property bool hasModel: AppViewModel.globalWizard.hasModel(illustration.slot)
    readonly property var modelLabels: AppViewModel.language !== undefined ? AppViewModel.globalWizard.modelLabels(illustration.slot) : []
    property bool modelFailed: false
    readonly property bool modelShown: modelLoader.item !== null && (modelLoader.item as ModelView).drawable
    // The row under the frame (hint, Reset view): its height is added to the 16:9 frame.
    readonly property real controlsHeight: illustration.modelShown ? controls.height + Theme.spacingXs : 0

    // A label over the picture or the model, centred on (centerX, centerY) of its parent.
    component IllustrationLabel: Rectangle {
        id: label

        property real centerX: 0
        property real centerY: 0
        property real drawingScale: 1 // the drawing's scale, 1 at 480 px
        property string text: ""
        property bool highlight: false

        x: label.centerX - label.width / 2
        y: label.centerY - label.height / 2
        width: labelText.implicitWidth + 2 * Math.max(2, Math.round(Theme.spacingXs * label.drawingScale))
        height: labelText.implicitHeight
        radius: Theme.radiusS
        color: Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.9)

        Text {
            id: labelText

            objectName: "illustrationLabelText"
            anchors.centerIn: parent
            text: label.text
            textFormat: Text.PlainText
            font.family: Theme.fontUiFamily
            font.weight: label.highlight ? Font.DemiBold : Font.Normal
            // Theme.fontUiSmall at full size, smaller with the drawing, never below 3/4 of it.
            font.pixelSize: Math.round(Theme.fontUiSmall.pixelSize * Math.max(0.75, Math.min(1, label.drawingScale)))
            color: label.highlight ? Theme.accent : Theme.textMuted
        }
    }

    implicitWidth: 480
    implicitHeight: 270 + illustration.controlsHeight
    Accessible.role: Accessible.Graphic
    Accessible.name: illustration.caption

    Rectangle {
        id: frame

        objectName: "illustrationFrame"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: illustration.height - illustration.controlsHeight
        color: Theme.surface
        radius: Theme.radiusM

        Image {
            id: image

            objectName: "illustrationImage"
            anchors.fill: parent
            anchors.margins: Theme.spacingS
            visible: !illustration.modelShown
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

                delegate: IllustrationLabel {
                    id: pictureLabel

                    required property var modelData

                    objectName: "illustrationLabel_" + pictureLabel.modelData.id
                    visible: image.status === Image.Ready
                    centerX: image.drawingX + pictureLabel.modelData.x * image.paintedWidth
                    centerY: image.drawingY + pictureLabel.modelData.y * image.paintedHeight
                    drawingScale: image.drawingScale
                    text: pictureLabel.modelData.text
                    highlight: pictureLabel.modelData.highlight
                }
            }
        }

        Loader {
            id: modelLoader

            // The rectangle the picture is painted in (16:9 inside the margins), so that the model
            // has the picture's framing: the view's fovY is vertical, a wider item would show more.
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Theme.spacingS, (parent.height - 2 * Theme.spacingS) * 16 / 9)
            height: modelLoader.width * 9 / 16
            active: illustration.hasModel && !illustration.modelFailed

            sourceComponent: ModelView {
                id: modelView

                // The focus came with a mouse press (ModelView takes focus on press): no focus ring.
                property bool pointerFocus: false

                objectName: "illustrationModel"
                // A slot without a model is never set (it would log a missing view file).
                slot: illustration.hasModel ? illustration.slot : ""
                dark: Theme.dark
                highlightColor: Theme.accent
                visible: modelView.drawable
                Accessible.role: Accessible.Graphic
                Accessible.name: illustration.caption
                Accessible.description: dragHint.text
                onFailed: illustration.modelFailed = true
                onActiveFocusChanged: {
                    if (!modelView.activeFocus)
                        modelView.pointerFocus = false;
                }

                // The first drag hides the hint for the session (passive: ModelView still gets it).
                PointHandler {
                    id: dragWatch

                    acceptedButtons: Qt.LeftButton
                    onActiveChanged: {
                        if (dragWatch.active)
                            modelView.pointerFocus = true;
                    }
                    onTranslationChanged: {
                        if (dragWatch.active && AppViewModel.globalWizard.modelHintVisible
                                && dragWatch.translation.length() >= Application.styleHints.startDragDistance)
                            AppViewModel.globalWizard.modelDragged();
                    }
                }

                // ModelView is no Control: its own keyboard focus ring (design system § 6).
                Rectangle {
                    objectName: "illustrationModelFocusRing"
                    anchors.fill: parent
                    anchors.margins: -Theme.focusRingWidth
                    radius: Theme.radiusS + Theme.focusRingWidth
                    color: "transparent"
                    border.width: Theme.focusRingWidth
                    border.color: Theme.accent
                    visible: modelView.activeFocus && !modelView.pointerFocus
                }

                Repeater {
                    model: illustration.modelLabels

                    delegate: IllustrationLabel {
                        id: modelLabel

                        required property var modelData
                        required property int index
                        // ModelView.labelPositions: the same labels in the same order.
                        readonly property var position: modelView.labelPositions.length > modelLabel.index
                                                        && modelView.labelPositions[modelLabel.index].id === modelLabel.modelData.id
                                                        ? modelView.labelPositions[modelLabel.index] : null

                        objectName: "illustrationModelLabel_" + modelLabel.modelData.id
                        visible: modelLabel.position !== null && modelLabel.position.visible
                        centerX: modelLabel.position !== null ? modelLabel.position.x : 0
                        centerY: modelLabel.position !== null ? modelLabel.position.y : 0
                        drawingScale: modelView.width / 480
                        text: modelLabel.modelData.text
                        highlight: modelLabel.modelData.highlight
                    }
                }
            }
        }
    }

    Item {
        id: controls

        objectName: "illustrationModelControls"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Math.max(dragHint.implicitHeight, resetView.implicitHeight)
        visible: illustration.modelShown

        Text {
            id: dragHint

            objectName: "illustrationDragHint"
            anchors.left: parent.left
            anchors.right: resetView.left
            anchors.rightMargin: Theme.spacingS
            anchors.verticalCenter: parent.verticalCenter
            visible: AppViewModel.globalWizard.modelHintVisible
            //: Hint under the rotatable 3D model of the device in a wizard step.
            text: qsTr("Drag to rotate")
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font: Theme.fontUiSmall
            color: Theme.textMuted
        }

        HButton {
            id: resetView

            objectName: "illustrationResetView"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            kind: "ghost"
            //: Button under the 3D model of the device: back to the step's view of the model.
            text: qsTr("Reset view")
            Accessible.name: resetView.text
            onClicked: (modelLoader.item as ModelView).resetView()
        }
    }
}
