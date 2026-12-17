// Combo box of the design system (ADR-0044 wrapper; plan 0073 F1, ADR-0488): the field has the
// theme surface and a 1 px border (no Material outline, no elevation), the height of the other
// controls (Theme.controlHeight) and the text vertically centred; the popup opens below the field
// (not over it) without a shadow. Width: set by the user of the control.
import QtQuick
import QtQuick.Controls
import HardwarioMonitor

ComboBox {
    id: control

    implicitHeight: Theme.controlHeight
    topInset: 0
    bottomInset: 0
    leftInset: 0
    rightInset: 0
    topPadding: 0
    bottomPadding: 0
    padding: Theme.spacingS
    font: Theme.fontUi
    focusPolicy: Qt.StrongFocus
    opacity: control.enabled ? 1 : 0.45

    indicator: Icon {
        x: control.mirrored ? control.padding : control.width - width - control.padding
        y: (control.height - height) / 2
        symbol: "expand"
        color: Theme.text
    }

    contentItem: Text {
        leftPadding: Theme.spacingXs
        text: control.displayText
        font: control.font
        color: Theme.text
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }

    background: Rectangle {
        implicitWidth: 120
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusM
        color: Theme.surface
        border.width: 1
        border.color: control.hovered || control.popup.visible ? Theme.textMuted : Theme.border

        FocusRing {
            control: control
        }
    }

    popup.y: control.height + Theme.spacingXs
    popup.background: Rectangle {
        radius: Theme.radiusM
        color: Theme.surfaceRaised
        border.width: 1
        border.color: Theme.border
    }
}
