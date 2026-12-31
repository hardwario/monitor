# 0074 — 3D device models in the wizards (analysis)

- **Status:** In progress (P1, P1b, P1c, P2 done 2026-12-11; APP pin 1 board check and P3 open); Approved 2026-12-11, Matej Strnad: "Approve plan 0074"; both phases, D1–D6; D7 and ADR-0501 added 2026-12-11
- **Milestone:** phase 1 (pictures rendered from the CAD model) in **2.0.0**; phase 2 (3D renderer) in **2.1** (decision D6)
- **Author:** Claude (analysis requested by Matej Strnad, 2026-12-11)
- **Related ADRs:** ADR-0496 (own QRhi renderer), ADR-0497 (shader baker), ADR-0498 (assets; limits amended by ADR-0502), ADR-0499 (CAD source, superseded), ADR-0500 (model from CAD outline, docs layout and photos), ADR-0504 (wheel and pinch), ADR-0002 (Qt LGPLv3), ADR-0003 (thin QML), ADR-0076 / ADR-0380 (wizard drawings),
  ADR-0489 (translatable labels over drawings), ADR-0006 (vendor binaries), ADR-0010 (CPM deps), ADR-0112 (LFS)
- **Depends on:** plan 0073 (label overlay, `Illustration.qml`)

## Context

Testers cannot tell the board, the connectors or pin 1 apart on the schematic wizard drawings
(Freelo 34539181). ADR-0489 adds labels; the question now is whether the wizards can show the real device in
3D (rotate, zoom, highlighted connector), and whether we can render it ourselves with Vulkan / OpenGL instead
of Qt Quick 3D.

### Source material found on Google Drive (2026-12-11, read-only, not downloaded)

| File | Content | Note |
|---|---|---|
| `CHESTER-M.STEP` (31 MB, 2024-03) | whole CHESTER-M assembly | check it matches the shipped revision |
| `WIMBER-R1.1-PCB-mechanics.step` (12.8 MB, 2026-11) | WIMBER board | plans 0070 / 0071 |
| `CHESTER-D1-R1.8-`, `C5-R1.3-`, `C6-R1.2-asm-top-names.pdf` | assembly drawings with designators | header names and pin 1 for labels |
| `chester-d1-top-*.png`, `chester-display-top-*.png` (~8 MB each) | product renders | usable as-is for display steps |

STEP is a CAD (B-rep) format: no renderer can draw it directly. Loading it at runtime needs OpenCASCADE (huge,
LGPL-2.1 + exception). Every option below therefore converts STEP **offline** to a mesh (glTF 2.0 `.glb`,
decimated to a budget of ~1–3 MB per device, in Git LFS) with a script in `tools/` (FreeCAD or CadQuery).

## Facts checked

- **Qt Quick 3D is GPLv3 only** for open-source users (listed under "Modules available under GNU General
  Public License v3" on the [Qt 6.8 licensing page](https://doc.qt.io/qt-6.8/licensing.html)). It is not
  installed in our Qt 6.8.3 either.
- **QRhi** (Qt's abstraction over Vulkan / Metal / Direct3D 11/12 / OpenGL) and **`QQuickRhiItem`** are in
  QtGui / QtQuick, header SPDX `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`
  — allowed by ADR-0002. `qrhi.h` says: "part of the RHI API, with limited compatibility guarantees"
  (may change between Qt minor versions; we pin 6.8 LTS, so it is a review point at each LTS move).
- **QtOpenGL** (`QOpenGLFunctions`, `QQuickFramebufferObject`) is LGPLv3.
- **Shaders for QRhi** must be `.qsb` files. The [Qt Shader Tools](https://doc.qt.io/qt-6.8/qtshadertools-index.html)
  runtime library (`QShaderBaker`) is LGPLv3 / GPLv2, but the **`qsb` command-line tool is GPLv3**; the page
  says nothing about its output. Qt Shader Tools is not in our Qt install or CI (`aqtinstall`) yet.
- The GUI sets no graphics API today (no `setGraphicsApi`, no `QT_QUICK_BACKEND`), so Qt picks the platform
  default: Direct3D 11 on Windows, Metal on macOS, OpenGL on Linux.

## Options

### A. Qt Quick 3D

Least code (load `.mesh` from `balsam`, a `View3D` in QML). **Blocked by ADR-0002**: the shipped binaries would
have to be distributed under GPLv3. The source is MIT (compatible), but the GUI loads the proprietary SEGGER
JLinkARM library into the same process (ADR-0006), which the FSF treats as a combined work; that is a legal
question, not an engineering one. Changing ADR-0002 is needed first. **Not recommended.**

### B. Own renderer on QRhi (`QQuickRhiItem`) — "our own Vulkan/OpenGL", portably

A `HWioModelView : QQuickRhiItem` in `app/gui` that draws a glTF mesh with whatever backend Qt Quick already
uses (Vulkan, Metal, D3D, OpenGL), so it works on all three platforms without changing the app's backend.

- Scope: glTF loader (`cgltf`, MIT, single header, pinned in CPM), vertex/index buffers, one PBR-lite or
  Blinn-Phong shader, orbit camera (drag / wheel / keyboard), highlight of named nodes ("J-Link header",
  "pin 1"), projection of 3D label anchors to 2D so the ADR-0489 labels follow the model, reset view.
  Estimate **1 500–2 500 lines of C++ plus tests**, 2–3 weeks.
- Shaders: compile at build time with `qsb` (GPLv3 tool; its output is our shader, but get a legal OK), or
  with a 50-line build tool of our own linking the LGPL `QShaderBaker`. Adds Qt Shader Tools to the Qt
  install and CI.
- Must keep a **2D fallback image** for machines where Qt Quick runs on the software backend (RDP, some VMs,
  broken drivers): `QQuickRhiItem` does not render there. So option B always includes option E.
- Memory-safety rules hold: vertex data as `std::span<const std::byte>`, no `reinterpret_cast` needed;
  render thread owned by Qt Quick, model loaded on a worker, handed over by value.
- Tests: CPU-side (loader, camera maths, anchor projection) in GoogleTest; rendering only as a smoke test
  with `QQuickWindow::grabWindow` on Linux llvmpipe in CI; macOS / Windows manual.
- `QRhi` API may change at the next LTS (Qt 6.11+): budget a review.

### C. Raw OpenGL or Vulkan directly

- **OpenGL** via `QQuickFramebufferObject` / `QOpenGLFunctions`: forces the whole Qt Quick scene onto OpenGL on
  every platform (`QQuickWindow::setGraphicsApi(OpenGL)`): deprecated on macOS, not the Windows default,
  more driver bugs on Windows than D3D11. Similar code size to B but fewer platforms well served.
- **Vulkan** directly: no Vulkan on macOS without MoltenVK (a new bundled binary), and much more code
  (swapchain interop with Qt Quick, memory management) than B.
- B already gives Vulkan where it is the backend. **Not recommended** over B.

### D. Third-party engine (Filament Apache-2.0, bgfx BSD, Magnum MIT)

Big dependencies with their own build systems, native-window interop with Qt Quick per platform, and a lot of
surface to keep pinned and patched for years. Overkill for showing one board. **Not recommended.**

### E. Pictures rendered offline from the CAD models (+ optional turntable)

The `tools/` script renders the glTF in Blender: one camera per wizard step with the connector highlighted,
light and dark variants, WebP in LFS, ADR-0489 labels from the existing `.labels.json`. Optional "drag to
rotate" from a 24–36-frame image sequence (~1–2 MB per device). **No runtime 3D code, no new Qt module, works
on software rendering.** About 1 week (pipeline + first CHESTER-M and WIMBER sets).

## Comparison

| | A Quick 3D | B QRhi own | C raw GL/VK | D engine | E offline |
|---|---|---|---|---|---|
| Licence fits ADR-0002 | **no** | yes (qsb: check) | yes | yes | yes |
| Real free rotation / zoom | yes | yes | yes | yes | turntable only |
| Works on RDP / software backend | no | no (needs E fallback) | no | no | **yes** |
| New runtime dependency | Qt module | cgltf, Shader Tools (build) | none | large | none |
| Code to maintain | small | medium | medium–large | large | script only |
| Effort | — | 2–3 weeks + E | 3–4 weeks | 4+ weeks | ~1 week |
| Qt LTS upgrade risk | low | medium (QRhi) | low | medium | none |

**Decided (D1):** B now, with E as the fallback (ADR-0496). A, C and D are rejected.

## Decisions requiring user confirmation

| Question | Options | Decision (by user) | ADR |
|---|---|---|---|
| D1 Approach | E now, B later if needed / B now (with E fallback) / A (needs ADR-0002 change) / C / D | **B now, with E as the fallback** ("Own 3D renderer now", 2026-12-11) | ADR-0496 |
| D2 Shader compiler | own `QShaderBaker` tool (LGPL) / `qsb` after legal OK | **own `QShaderBaker` tool** (2026-12-11) | ADR-0497 |
| D3 Model size | ≤ 3 MB per device / ≤ 10 MB per device | **≤ 3 MB per device** (2026-12-11) | ADR-0498 |
| D4 First devices | CHESTER-M and WIMBER / CHESTER-M only | **CHESTER-M only** (2026-12-11) | — (scope) |
| D5 CAD source | hardware team exports / the Drive files as they are | **the Drive files** (2026-12-11) | ADR-0499 |
| D6 Release | everything after 2.0.0 / pictures in 2.0.0, 3D in 2.1 | **pictures in 2.0.0, 3D renderer in 2.1** ("fallback images in 2.0.0 and 3D rendering in 2.1", 2026-12-11) | — (release scope) |
| D7 Cable orientation | plugged cable + red wire / relabel only | **plugged cable + red wire, "Red wire" label, step text "The red wire goes on the side of the white dot."** (2026-12-11) | ADR-0501 |
| D8 Silkscreen text in the rendered pictures (ADR-0076: no text in images) | keep the real board printing / outlines only | *proposed: keep* (question not answered 2026-12-11) | — |
| D9 Phase 2 texture support | one base-colour texture per material / colours only | **one base-colour texture per material** (2026-12-11) | — (amends ADR-0498 limits) |
| D11 Phase 2 branch and Shader Tools | branch / install | **branch `strnad/impl-0074-3d` from the phase 1 commit; Qt Shader Tools installed by the user with apt (`qt6-shadertools-dev`, `qt6-base-private-dev`, system Qt 6.10 for local builds; CI installs `qtshadertools` with aqt)** (2026-12-11) | — |
| D12 3D highlight and "Connect here" anchor | frame on the board + label next to it / tint the header only | **frame on the board as in the pictures, cable only where its header is highlighted, "Connect here" next to the frame, 16:9 framing** (2026-12-21: "Approve both") | ADR-0503 |
| D10 Layout source in the repo | commit `tools/models/sources/chester-m-r3.4-top.png` via LFS / URL only | *proposed: commit* (not answered) | — |

## Design (for option B, decided)

### User experience

- A wizard step whose illustration slot has a `<slot>.view.json` shows the 3D model instead of the drawing, in
  the same 480 × 270 frame. It opens at the step's camera pose; moving to the next step animates the camera
  (250 ms, none with reduced motion).
- Drag rotates (orbit, pitch limited to ±80°), the wheel or pinch zooms (limited), double-click or the
  **Reset view** button returns to the step's pose; arrow keys rotate and `+` / `-` zoom when the view has focus.
  *Since 2026-12-28 (ADR-0504):* the wheel zooms only with Ctrl, or once the user has clicked, dragged or focused
  the model, and not beyond the zoom limit; otherwise it scrolls the page. Pinch works on touch screens and
  touchpads; the page never takes over a drag on the model.
- The step's connector is highlighted in `Theme.accent`; the ADR-0489 labels follow their 3D anchors and are
  hidden when the anchor faces away from the camera.
- A short hint "Drag to rotate" under the frame until the first drag in a session.
- Fallback (software backend, model or shader failure): the generated `<slot>[-dark].png` with its 2D labels
  (PNG: built into QtGui; the shipped Qt has no WebP plugin); no error dialog, one warning in the log.
- Accessibility: `Accessible.Graphic` with the step caption, as today. Light and dark theme: background and
  highlight colours come from `Theme`.
- New strings: "Reset view", "Drag to rotate" (5 languages).

### CLI

None (GUI-only presentation).

### Modules

- `app/gui/src/model3d/` (GUI only, ADR-0004 not affected):
  - `gltf_model.h/.cpp`: `[[nodiscard]] std::expected<Model, hwio::Error> loadGltfModel(std::span<const std::byte>)`.
    cgltf (MIT, C; **1.15**, archive `https://github.com/jkuhlmann/cgltf/archive/refs/tags/v1.15.tar.gz`, SHA-256
    `84e352092e5cd6aab7f66de62ddb66beb5e6f18d412ca9d12950d7a55bfef25a`, pinned in `cmake/HWioDeps.cmake`, row in
    `packaging/common/licenses.cmake`, text `packaging/common/licenses/cgltf-MIT.txt`, Settings → About) is
    used only in this translation unit: SYSTEM include, `cgltf_data` in a `std::unique_ptr` with a
    `cgltf_free` deleter, `cgltf_parse` from memory only, `cgltf_validate` mandatory, any buffer or image with a
    `uri` rejected (no file access), Draco / meshopt extensions rejected. `Model`: positions, normals,
    indices, texture coordinates, per-node draw ranges and names, materials (base colour factor and at most one
    embedded base-colour texture, D9: PNG in a buffer view, decoded with `QImage`, ≤ 2048 × 4096 px). Limits below.
    S2 (2026-12-11): the three CPU-side files form the static library `hwio_gui_model3d` (QtCore + QtGui only,
    linked by `hwio_gui`, the unit tests and the fuzz targets); cgltf is built as the static C library
    `hwio_cgltf` and only `gltf_model.cpp` includes it. Every node with a mesh becomes a part (name + one draw
    range per primitive, with its material); positions and normals are baked into model space with the node's
    world matrix. Errors use the existing code `internal.unexpected` with an English detail (no new error id:
    the errors are only logged). cgltf's `CGLTF_ATOF` is replaced by a locale-independent parser
    (`cgltf_atof.cpp`, `QByteArrayView::toDouble`): the default `atof()` follows the process locale, which
    `QGuiApplication` sets from the system, so Czech, German, Polish and Slovak systems read `0.5` as 0
    (found by the tests on a `cs_CZ` machine; regression test `NumbersDoNotDependOnTheLocale`).
  - `view_spec.h/.cpp`: parses `<slot>.view.json` (the format written by P1, see
    `tools/models/render_views.py`): `device`, `camera` {`target` [x, y, z], `yaw`, `pitch`, `distance`,
    `fovY` (vertical field of view, optional, default 30°)}, `highlight` (node names, optional), `labels`
    [{`id`, `point` [x, y, z], `normal` (optional, default +Y), `highlight` (optional, as in
    `<slot>.labels.json`)}]. Unknown keys are ignored. Whether a label id has a text and whether the
    highlighted nodes exist in the model is checked in S4 (the caller that knows both).
  - `orbit_camera.h/.cpp`: pure maths (view/projection matrices, limits, animation, anchor projection) — no Qt
    Quick, fully unit tested. Convention of `render_views.py`: eye = target + distance · (cos pitch · sin yaw,
    sin pitch, cos pitch · cos yaw), +Y up, near 0.005 m, far 2 m; OpenGL clip space (the renderer applies
    `QRhi::clipSpaceCorrMatrix()`). Limits: pitch ±80°, distance 0.03–0.6 m, fovY 5–90°; animation eases
    (smoothstep), yaw takes the shorter way. Anchor projection: visible when in front of the near plane,
    the normal faces the eye and the point is inside the viewport.
  - `model_view.h/.cpp`: `HWioModelView : QQuickRhiItem` (QML element `ModelView`), properties `slot`, `dark`,
    `highlightColor`, `labelPositions` (list of {id, x, y, visible}), signal `failed()`.
    - **Threads.** The model and view files are parsed synchronously on the GUI thread when `slot` changes
      (≤ 3 MB, a few ms); no extra thread. The camera and the label positions are computed on the GUI thread
      from `orbit_camera` (the item knows its size), so the renderer writes nothing back. The renderer
      (`QQuickRhiItemRenderer`, render thread) owns all QRhi resources and gets mesh, camera and colours by
      value in `synchronize()` (GUI thread blocked by Qt Quick). *Since 2026-12-28 (review of PR 32):* everything
      that can fail is created in `initialize()` or `synchronize()`, which Qt Quick calls one after the other;
      the end of the same `synchronize()` queues the error to the item, which emits `failed()`. `render()` only
      uploads and draws. The item remembers the error: a permanent one (base resources, pipeline) fails every
      later slot, a model's error the later slots of that model.
    - **Backend check.** When the item gets a window, `failed()` is emitted unless the window's
      `QSGRendererInterface::graphicsApi()` is one of OpenGL, Vulkan, Metal, Direct3D 11, Direct3D 12
      (allow-list; Software, OpenVG and Null fall back).
    - **Highlight.** Each node is drawn as its own index range with the highlight colour in a uniform (no
      integer vertex attributes: GLSL 100 es / 120 have none). *S4 fix (2026-12-21, approved by the user, D12, ADR-0503):* the view shows what
      the picture shows (`view_scene.h`, the rules of `render_views.py`): a flat frame in the highlight
      colour on the board around the highlighted nodes (1.5 mm out, 0.5 mm wide; the plugged cable covers
      the header itself), and the cable of a header only in the view that highlights that header. The
      model view takes the picture's painted 16:9 rectangle, so both have the same framing.
    - S3 (2026-12-11): besides the four properties and `failed()`, the item has `Q_INVOKABLE resetView()`
      (needed by the reset test and by S4's Reset view button) and handles drag, wheel, arrow / `+` / `-` keys
      and double-click itself (C++ input handlers, so QML stays thin). The step animation uses
      `reducedMotionRequested()` (what `AppViewModel.reducedMotion` reads); no extra property. The background is
      transparent (`alphaBlending`), so the `Theme.surface` behind shows through; `dark` only lowers the ambient
      light. One uniform block per draw range (dynamic offset) carries base colour, texture flag and highlight;
      a 1 × 1 white texture is bound for untextured materials; textures are not mipmapped (NPOT on GLES 2).
      `failed()` is not emitted for an empty slot (nothing to fall back from). The model and view files are in
      the test resources of `tst_gui` only; the app's resources get them in S4.
  - Shaders `model.vert` / `model.frag` (one Blinn-Phong light + ambient, MSAA 4×).
- `tools/shaderbake/` (ADR-0497) and a CMake function `hwio_bake_shaders()`. The GUI links `Qt6::GuiPrivate`
  (QRhi) and the tool links `Qt6::ShaderToolsPrivate` (`QShaderBaker`); both are Qt private modules with no
  binary-compatibility promise (see risks).
- `Illustration.qml`: uses `ModelView` when `globalWizard.hasModel(slot)`; on `failed()` switches to the image
  for that slot.
- `WizardViewModel`: `hasModel(slot)`, `modelLabels(slot)` (translated texts), reusing ADR-0489 label ids;
  `illustrationPath()` (today hard-coded to `.svg`) also finds `<slot>[-dark].png`; the resource glob in
  `app/gui/CMakeLists.txt` adds `assets/models/*.glb` and `assets/wizard/*.view.json`.
- `tools/models/`: `step_to_glb.py` (FreeCAD headless: STEP → glTF, node names kept) and `render_views.py`
  (Blender headless: decimate to budget, materials, render fallback PNG light/dark, write 2D `labels.json`).
  Tool versions recorded in `tools/models/README.md`; outputs committed via LFS.

### Errors and limits

Model and view files are application resources, so their errors are logged (`hwio.gui.model3d`) and the step
falls back to the picture; nothing is shown to the user. Limits: `.glb` ≤ 3 MiB, ≤ 90 000 vertices
(position + normal + UV since D9, 32 bytes each ≈ 2.9 MB, below the file cap; was 120 000 × 24 bytes),
≤ 270 000 indices (3 per vertex), ≤ 512 nodes, ≤ 1 024 primitives, ≤ 64 materials, ≤ 4 images, each a PNG of
≤ 1 MiB and ≤ 2048 × 4096 px (8 Mi px, no side over 4096 px), names ≤ 128 bytes; `view.json` ≤ 16 KiB, ≤ 16
labels, ≤ 32 highlighted nodes, ids 1–32 characters `a-z 0-9 -`, coordinates within ±10 m. One model loaded at
a time, released when the wizard closes. (The real CHESTER-M model: 13 168 vertices, 28 404 indices, 43 parts,
80 primitives, 19 materials, one 1839 × 2627 px texture.) ADR-0498 still names 120 000 vertices and 360 000
indices: amended here by D9.

### Scope of the first version (D4)

CHESTER-M only: slots `chester-app-cable`, `chester-lte-cable`, `chester-lrw-cable`, `chester-power`. Every
other slot keeps its SVG drawing. The J-Link cable itself is not modelled; the connector is highlighted and
labelled "Connect here".

## Implementation steps

### Phase 1 — 2.0.0: pictures rendered from the CAD model

The CHESTER-M slots get the PNG pictures (light and dark) and their 2D labels instead of the SVG drawings.
No renderer, no new Qt module, no new library in the app.

- [x] P1 `tools/models` pipeline (`step_to_glb.py`, `build_chester_m.py`, `render_views.py`, README with tool
      versions and sources); build the coloured CHESTER-M R3.4 model from the STEP outline, the docs layout and
      photos (ADR-0500); write the four `<slot>.view.json`; render
      `<slot>[-dark].png` and `<slot>.labels.json`. Commit pictures, labels, view files and the `.glb`
      (`*.glb` added to `.gitattributes` first) via LFS; the `.glb` and view files are not bundled in the app yet.
- [x] P1b Cable orientation (ADR-0501): model the 2 × 5 1.27 mm flat-cable plug with grey ribbon and red wire,
      seated correctly on the APP / LTE / LRW headers; close-up cameras; label `red-wire` instead of `pin-1`;
      APP pin 1 checked on a real R3.4 board (release blocker).
- [x] P1c Code and texts: label id `red-wire` ("Red wire"); CHESTER cable step texts add "The red wire goes on
      the side of the white dot."; translations in all five languages; tests.
- [x] P2 `WizardViewModel::illustrationPath()` / `illustrationUrl()` use `<slot>[-dark].png` when present, else
      the SVG; the SVGs of the four CHESTER-M slots are removed once the PNGs are in. Tests updated.
- [ ] P3 User docs screenshots of the CHESTER-M wizard steps, 2.0.0 release notes.

### Phase 2 — 2.1: own 3D renderer

- [x] S1 Toolchain: Qt Shader Tools (`qtshadertools`) in developer docs and every CI / release `aqtinstall`
      (Linux, macOS, Windows); `tools/shaderbake` + `hwio_bake_shaders()`; `Qt6::GuiPrivate` for the GUI;
      cgltf pinned in `HWioDeps.cmake` with its licence row and text; a Linux CI job running the GUI render
      tests under `xvfb` with `QT_QPA_PLATFORM=xcb` and Mesa llvmpipe (the existing GUI tests use `offscreen`,
      where Qt Quick may render in software). *cgltf part done 2026-12-11 (with S2). Rest done 2026-12-21:
      `qtshadertools` in every `aqtinstall` list of `ci.yml`, `release.yml` and `packaging/linux/Containerfile`,
      README requirements; `tools/shaderbake` (`hwio-shaderbake`, not instrumented under sanitizers / coverage)
      and `hwio_bake_shaders()` (`cmake/HWioShaders.cmake`, `.qsb` into the build tree as resources
      `:/hwio/shaders/`); `Qt6::GuiPrivate` / `ShaderToolsPrivate` found as components only on Qt 6.9+ (6.8
      defines them in the module packages); CI job `linux-render` (`-DHWIO_GUI_RENDER_TESTS=ON`,
      `ctest -L render` under `xvfb-run`, `LIBGL_ALWAYS_SOFTWARE=1`); the fuzz job runs `gltf_model_fuzz` and
      `view_spec_fuzz` 5 minutes each (timeout 60 min). Xvfb is not installed locally: the `linux-render` job
      itself is first checked by CI.*
- [x] S2 `gltf_model`, `view_spec`, `orbit_camera` with GoogleTest (valid files, every limit, malformed input,
      projection maths); fuzz target for `loadGltfModel` like the existing fuzzers. *Done 2026-12-11: 57 tests
      (`app/gui/tests/model3d`, debug and ASan + UBSan), fuzz targets `gltf_model_fuzz` and `view_spec_fuzz`
      (`app/gui/fuzz`, `linux-fuzz` preset) 10 minutes each without findings; the CI fuzz job does not run them
      yet (CI workflows are part of S1).*
- [x] S3 `HWioModelView` renderer and shaders; label positions; Qt Quick Test for the QML API. *Done
      2026-12-21: `app/gui/src/model3d/model_view.{h,cpp}`, `app/gui/shaders/model.{vert,frag}`;
      `tst_model_view.qml` (9 tests, `QT_QUICK_BACKEND=software`: registration, properties, `failed()`, label
      positions, drag / keys / wheel / double-click, `resetView()`) in debug, ASan + UBSan and TSan;
      `render/tst_model_view_render.qml` (window grab: model and highlight pixels, reset restores the picture)
      only in `linux-render`. Rendering checked locally headless (QQuickRenderControl) on Vulkan and OpenGL
      (radeonsi): textured board, highlight, step poses match the phase 1 pictures. TSan found Qt's internal
      thread pool in `QImage::convertToFormat()` for large textures (uninstrumented Qt): the loader now
      converts in strips below Qt's threading threshold (test `LargeTextureConvertsEveryPixel`).*
- [x] S4 `Illustration.qml` / `WizardViewModel` integration (`.glb` and view files into the resources), fallback
      to the phase 1 PNGs, Reset view, hint; strings in all five languages (`update_translations`, 0 unfinished).
      *Done 2026-12-21: models and view files in the app's resources; `WizardViewModel::hasModel()` /
      `modelLabels()` (parsed once; label ids checked), `modelHintVisible` / `modelDragged()` on the global
      instance (hint per session). `ModelView` got a read-only `drawable` (known synchronously; `failed()` is
      queued), so the picture stays until the model is drawable: no empty frame; after `failed()` the
      illustration keeps pictures (one warning). `ModelView` in a `Loader` only for model slots (released when the
      wizard closes). Row under the frame while the model is shown: hint (passive `PointHandler`) and ghost
      [Reset view]; keyboard-only focus ring. Tests: `wizard_test`, `connect_wizard_test`, `tst_wizard` /
      `tst_connect_wizard` (now `QT_QUICK_BACKEND=software`), `tst_model_view`; `render/tst_illustration_render.qml`
      only in `linux-render` (not run locally, no Xvfb). Drawing, drag, hint, Reset view, focus ring and slot
      changes checked locally with an offscreen `QQuickWindow::grabWindow` harness on OpenGL (radeonsi).*
- [x] S4b Findings of the independent code review of PR 32 (approved 2026-12-28, "Fix all six"): render errors reach
      the item at once and also for later slots; no pipeline without base resources; wheel and pinch (ADR-0504);
      valid fuzz seeds written by the build (`gltf_model_seeds`) instead of the real model, which `-max_len` cut
      to an invalid file; a render test that notices a flipped or shifted picture. Tests: `tst_model_view` (input),
      `tst_model_view_faults` (injected render errors on QRhi's Null backend, no GPU needed; also in
      `linux-render`), `render/tst_model_view_render`, `GltfModelFuzzSeeds`.
- [ ] S5 Docs (user docs mention rotating the model), 2.1 release notes, plan status Done.

## Tests and verification

**Phase 1 (2.0.0):** Qt Quick Test: the four CHESTER-M slots show their PNG (light and dark) with all labels
from `<slot>.labels.json`, other slots their SVG; `tools/check-lfs.sh`; qmllint; manual look at 125 % and 200 %
scaling in both themes on Linux, Windows and macOS; a tester compares the pictures with a real CHESTER-M.

**Phase 2 (2.1):**


- GoogleTest: loader, view parser, camera, projection; limits and malformed files; ASan + UBSan and TSan builds.
- Fuzz: `loadGltfModel` and the view parser, 10 minutes each without findings.
- Qt Quick Test (existing `offscreen` jobs): with `QT_QUICK_BACKEND=software` the CHESTER-M slots show the PNG
  fallback and other slots their SVG; `failed()` switches to the image.
- Qt Quick Test in the xvfb + llvmpipe job (S1): `Illustration` shows `ModelView` for CHESTER-M slots; Reset
  view restores the pose; a window grab shows the model area is not plain background.
- clang-tidy zero findings, clang-format, qmllint, `check_translations`, `tools/check-lfs.sh`, `tools/check-includes.sh`.
- Manual: Linux (Vulkan and OpenGL: `QSG_RHI_BACKEND=vulkan|opengl`), Windows (D3D11), macOS (Metal), the fallback
  forced with `QT_QUICK_BACKEND=software` on each OS (remote desktop often still has D3D11 via WARP); light and dark theme; 125 % and 200 % scaling; keyboard only;
  pinch and one-finger drag on a touch screen, pinch on a touchpad (each OS).

## Risks and open points

- `CHESTER-M.STEP` is from 2024-03; the revision check is ours (ADR-0499).
- CAD models may contain supplier parts that must not be published (the repository is public, MIT).
- Decimation to 3 MB must keep headers and the pin-1 marker recognisable.
- Local builds use the Ubuntu system Qt 6.10 (`qt6-shadertools-dev`, `qt6-base-private-dev`), CI and releases Qt 6.8
  LTS: the private QRhi / `QShaderBaker` code must compile and behave the same on both; CI is the check for 6.8.
- `QRhi` and `QShaderBaker` are Qt private APIs (`GuiPrivate`, `ShaderToolsPrivate`) with no binary-compatibility
  promise: we ship our own Qt build of 6.8 LTS, so this is a review at every Qt upgrade; a Linux distribution
  package built against a different system Qt patch release must be rebuilt, not just relinked.
- FreeCAD's glTF export must keep component names usable as node names for highlights; if not, the view file
  names nodes by index (decided during S5, reported back to the user).
