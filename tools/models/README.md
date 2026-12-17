# 3D device models for the wizards (plan 0074, ADR-0498, ADR-0500)

The pipeline makes `app/gui/assets/models/<device>.glb` and the fallback pictures of the wizard illustration
slots: `app/gui/assets/wizard/<slot>.png`, `<slot>-dark.png` and `<slot>.labels.json`. It renders them from
the hand-written camera files `<slot>.view.json`. Only CHESTER-M is modelled so far (plan 0074, D4).

## Tools

| Tool | Version | Used for |
|---|---|---|
| FreeCAD | 1.1.4 (snap `freecad`, `freecad.cmd`) | `step_to_glb.py`: part sizes and positions from the STEP file |
| Blender | 5.3.1 (snap `blender`, classic) | `build_chester_m.py` (model), `render_views.py` (pictures, labels; Cycles on the CPU) |

The FreeCAD snap is strictly confined: it sees only non-hidden files under `$HOME`, not `/tmp`. Run every step
at low priority with Blender limited to 5 threads, and set `PYTHONDONTWRITEBYTECODE=1` so that no `__pycache__`
lands in the repository.

## Sources (CHESTER-M, hardware revision R3.4)

| Source | Where | Date | Used for |
|---|---|---|---|
| `CHESTER-M.STEP` (31 MB, SolidWorks 2020, AP214) | HARDWARIO Google Drive, <https://drive.google.com/file/d/1ThD4YPC-uTNo5tI-C4OxAuodjFXbnXV7> | modified 2024-03-12 | Board outline (93 × 133 × 1.5 mm), 4 mounting holes (Ø 2.5 mm at x ±40, y ±60 mm), and the sizes and positions of the JST XH connectors, Phoenix PTSA terminal blocks, supercapacitors and the TE 2118310-1 part. Not committed. |
| `sources/chester-m-r3.4-top.png` (1839 × 2627 px, Git LFS; D10) | <https://docs.hardwario.com/assets/images/documentation-top-bd99f890f646f7478946c162154a0b62.png>, on the page <https://docs.hardwario.com/chester/hardware-description/chester-m/> | downloaded 2026-12-11 | To-scale top layout of CHESTER **R3.4** (printed on it). It is the silkscreen texture of the board and the source for the positions of every part not in the STEP. |
| `chester-m-enclosure-d98d2f763fde6090403677c73b2fd524.webp` (not committed) | the same docs page | downloaded 2026-12-11 | Colours only (orange board, white silkscreen, green terminal blocks, white JST connectors, blue supercapacitors, black battery holder, metal shields). |

The STEP board is a blank slab: it has no SWD headers, modules, markings or battery holder (ADR-0500). The layout
was registered to it with the 4 mounting holes. The holes sit at layout px (131.6, 130.6) and the three other
corners, so the scale is 19.675 px/mm. Spot checks agree within about 1 mm: terminal block TB1, the
supercapacitors and the BATTERY connector from the STEP against the layout drawing. No systematic comparison
was made.

**APP pin 1 not verified on a board.** It is deduced from the layout's key gap (pin 7 missing) and the
silkscreen dot (bottom right, towards the battery). LTE and LRW pin 1 (top left) follow the same rule. A
wrong deduction would show the cable reversed: checking it on a real R3.4 board blocks the release
(ADR-0501).

**The model has not yet been compared with a real CHESTER-M R3.4 board** (ADR-0500: a tester compares the
pictures before the release).

## Supplier parts

The repository is public (MIT). **No supplier CAD geometry is in the model.**

- From the STEP, `step_to_glb.py` keeps only bounding boxes in `chester-m-step-parts.json`. This covers the
  JST B2B…B8B-XH-A connectors, the Phoenix PTSA-1.5-5/6/8-3.5-Z terminal blocks, the TE 2118310-1 part and the
  SCCS20B505PRBLE capacitors.
- `build_chester_m.py` builds every part as its own simple geometry from those boxes and the pin positions.
  JST XH: an open shroud with pins. PTSA: one green body per position, with a release button and a wire entry.
  Supercapacitors: cylinders. TE part: a plain plate.
- The parts missing from the STEP are drawn from the layout: SWD headers 2 × 5 1.27 mm (pin 7 is the key),
  modules (GNSS, LTE, LRW, APP/BLE), SIM holder, battery holder and C cell, button, LED, U.FL connector and QWIIC
  connectors.
- The cell has no manufacturer logo or text.

## Nodes (glTF node names, used by `view.json` highlights)

| Node | Part |
|---|---|
| `board` | PCB, its top face textured with the layout |
| `swd_app`, `swd_lte`, `swd_lrw` | SWD headers APP / LTE / LRW. Pin 1: LTE and LRW top left (layout dot); APP bottom right, from the key pin (pin 7) position and the dot next to it |
| `cable_app`, `cable_lte`, `cable_lrw` + `…_red_wire` | J-Link 9-pin Cortex-M adapter cable (ADR-0501). The 2 × 5 1.27 mm IDC plug sits on the header, with a short 10-wire grey ribbon towards the board edge. Wire 1 (red) is on the pin-1 end: wires 2k-1 / 2k belong to row k counted from pin 1. The plug's blocked hole is over the missing pin 7. Not a board part: `render_views.py` shows it only in the view that highlights its header |
| `conn_battery`, `conn_system`, `conn_tamper`, `conn_btn_led`, `conn_block_a`, `conn_block_b`, `conn_1wire_1`, `conn_1wire_2`, `conn_i2c` | JST XH connectors (layout names) |
| `tb1` … `tb6` | terminal blocks |
| `supercap_1` … `supercap_4` | supercapacitors (1/2 left upper/lower, 3/4 right) |
| `battery_holder`, `battery_cell` | C-cell holder and cell |
| `module_gnss`, `module_lte`, `module_lrw`, `module_app_ble`, `sim_holder`, `button`, `led`, `ant_ext_ufl`, `qwiic_1`, `qwiic_2`, `chip_black` | parts drawn on the layout |
| `edge_part` | TE 2118310-1 along the top edge (its function is not identified; drawn as a plain plate) |

## View files

`app/gui/assets/wizard/<slot>.view.json` uses glTF model space: metres, +Y up, and the same frame as the STEP.
This means x points right on the layout, and +z points towards the terminal blocks (the bottom of the layout).

```json
{"device": "chester-m",
 "camera": {"target": [x, y, z], "yaw": 0, "pitch": 68, "distance": 0.195, "fovY": 18},
 "highlight": ["swd_app"],
 "labels": [{"id": "app", "point": [x, y, z], "normal": [0, 1, 0], "highlight": true}]}
```

- The camera is at `target + distance · (cos pitch · sin yaw, sin pitch, cos pitch · cos yaw)` and looks at
  the target. `fovY` is the vertical field of view in degrees.
- The label ids are those of ADR-0489. `highlight` puts a label in the accent colour.

## Commands (from the repository root)

```sh
export PYTHONDONTWRITEBYTECODE=1
# 1. STEP -> part boxes (only when the STEP changes; the JSON is committed)
HWIO_STEP_IN=$PWD/build/models-work/CHESTER-M.STEP HWIO_PARTS_JSON=$PWD/tools/models/chester-m-step-parts.json \
  nice -n 19 ionice -c 3 freecad.cmd tools/models/step_to_glb.py
# 2. Model (reads the layout from tools/models/sources/chester-m-r3.4-top.png)
nice -n 19 ionice -c 3 blender -b -t 5 --python tools/models/build_chester_m.py -- \
  --parts tools/models/chester-m-step-parts.json --out app/gui/assets/models/chester-m.glb
# 3. Pictures and labels (about 1 minute per picture at 96 samples with 5 threads)
nice -n 19 ionice -c 3 blender -b -t 5 --python tools/models/render_views.py -- \
  --model app/gui/assets/models/chester-m.glb --wizard-dir app/gui/assets/wizard \
  chester-app-cable chester-lte-cable chester-lrw-cable chester-power
tools/check-lfs.sh --untracked
```

`render_views.py` writes:

- the pictures at 960 × 540, on `Theme.surface` (light `#F5F6F8`, dark `#262833`), with the highlighted nodes
  and a thin frame 1.5 mm around them on the board in `Theme.accent`, which leaves the pin-1 dot visible (light `#0B5FCC`, dark `#79B8FF`);
- the projected labels.

It stops if a label falls outside the picture, and warns if a label's anchor is hidden behind a part. A view
without labels (`chester-power`) gets no labels file: the wizard tests expect that slot to have no labels.
