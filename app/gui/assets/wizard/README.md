# Wizard illustrations (ADR-0076)

Illustration slots of the wizards (plan/features/0007 § Illustration slots; 0008–0010 add their own). Each slot is a
file `<slot-id>.png` (960 × 540 px, shown at 480 × 270 logical px) or `<slot-id>.svg` (480 × 270 logical px), with an
optional dark variant `<slot-id>-dark.png` / `-dark.svg`; the PNG wins when both exist (plan 0074 P2, ADR-0498). A slot
without a dark variant is shown on the `surface` background. Images contain **no text**: the caption and the labels
(below) are separate translatable texts. The files are stored with **Git LFS** (`.gitattributes`:
`app/gui/assets/wizard/*.svg`, `*.png`) and compiled into the QML module `HardwarioMonitor`
(`qrc:/qt/qml/HardwarioMonitor/assets/wizard/`). Replacing a file needs no code change.

`jlink-usb`, `stm32-swd-cable`, `nrf-swd-cable` and `placeholder` are **placeholders**: a dashed outline frame and the
Material Symbol of the topic (paths from the icons in `../icons`, Apache License 2.0, see `../icons/README.md`), the
slot id only in the SVG `<title>`. `chester-app-cable`, `chester-lte-cable`, `chester-lrw-cable` and `chester-power`
(light and `-dark`) are **PNG pictures rendered from the CHESTER-M CAD model** (plan 0074 phase 1, ADR-0498,
ADR-0499; pipeline and camera files `<slot-id>.view.json` in `tools/models`): close-ups of the board with the J-Link
10-pin 1.27 mm flat cable seated on the programming connector of the step, its red wire on the side of the white dot
(ADR-0501). They replace the schematic SVG drawings of plans 0051 and 0069. **APP pin 1 is deduced from the board
layout and must still be checked on a real CHESTER-M R3.4 board** (`tools/models/README.md`).

**Labels (ADR-0489, plan 0073 F2, ADR-0501).** The cable pictures name the board, the programming connector of the
step and the red wire, but the text is not in the image: `<slot-id>.labels.json` (plain Git, shared by the light and
the dark variant) lists the labels, and `Illustration.qml` draws them over the image in the UI language, scaled with
the picture. Each label is `{"id", "x", "y", "highlight"?}`: `x` / `y` are the label's centre as fractions (0..1) of the
painted picture; `highlight` puts it in the accent colour (the connector of the step and "Connect here"). The ids and
their source texts (context `hwio::gui::Wizard`, `WizardViewModel::illustrationLabelText`) are `board` "CHESTER",
`app` "APP", `lte` "LTE", `lrw` "LRW", `red-wire` "Red wire", `pin-1` "pin 1" (for other drawings) and
`connect-here` "Connect here"; a file holds at most 16 labels and 16 KiB. The labels are written by the render
pipeline together with the picture; **when a picture is rendered again, its labels are written again too.**

| Slot | Shows | Caption source text | Image / placeholder symbol | Labels (ADR-0489) |
|---|---|---|---|---|
| `jlink-usb` | J-Link connected to a computer by USB | "Connect the J-Link to your computer with a USB cable." | `probe` | — |
| `chester-app-cable` | flat cable on the application MCU's programming connector | from the profile guide (`TargetProfile::connectionGuide`, ADR-0077) | PNG render (ADR-0498) | `chester-app-cable.labels.json`: CHESTER, APP (highlighted), Red wire, Connect here |
| `chester-lte-cable` | flat cable on the LTE MCU's programming connector | from the profile guide | PNG render (ADR-0498) | `chester-lte-cable.labels.json`: CHESTER, LTE (highlighted), Red wire, Connect here |
| `chester-lrw-cable` | flat cable on the programming connector of the CHESTER LoRaWAN module (plan 0040) | from the profile guide | PNG render (ADR-0498) | `chester-lrw-cable.labels.json`: CHESTER, LRW (highlighted), Red wire, Connect here |
| `stm32-swd-cable` | J-Link SWD wires (SWDIO, SWCLK, GND, VTref) to an STM32 chip (plan 0039) | from the profile guide | `device` | — |
| `nrf-swd-cable` | J-Link SWD wires (SWDIO, SWCLK, GND, VTref) to a Nordic chip (plan 0057) | from the profile guide | `device` | — |
| `chester-power` | CHESTER with batteries / USB-C power | from the profile power hint (`DeviceProfile::powerHintSourceText`) | PNG render (ADR-0498) | — |
| `setup-welcome` | CHESTER, a J-Link and a laptop (setup wizard Welcome, plan 0008) | — (decorative) | `placeholder` | — |
| `placeholder` | neutral frame (fallback for an unknown slot) | — | `placeholder` | — |

A Qt Quick Test (`tst_wizard.qml`) and a GTest (`WizardIllustrations`) check that every slot of this table and every
illustration slot of a device profile's connection guide resolves to a file, and that every `*.labels.json` belongs
to a slot, parses, and every label resolves to a text inside the drawing.
