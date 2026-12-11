# ADR-0496 — 3D device models in the wizards: own renderer on QRhi

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11: "Own 3D renderer now") (plan [0074](../features/0074-wizard-3d-models.md), D1).
  Extends ADR-0076, ADR-0380 and ADR-0489.

## Context

Testers cannot tell the board, the connectors or pin 1 apart on the schematic wizard drawings. CAD (STEP)
models of CHESTER-M and WIMBER exist. Qt Quick 3D is GPLv3 only, which ADR-0002 does not allow.

## Options considered

1. **Qt Quick 3D.** Rejected: GPLv3 only (ADR-0002); the GUI process also loads the proprietary JLinkARM library.
2. **Own renderer on QRhi (`QQuickRhiItem`).** Chosen: LGPLv3, uses whichever backend Qt Quick runs on
   (Vulkan, Metal, Direct3D, OpenGL).
3. **Raw OpenGL or Vulkan.** Rejected: OpenGL would force the whole scene onto OpenGL (deprecated on macOS);
   Vulkan needs MoltenVK on macOS and much more code.
4. **Third-party engine (Filament, bgfx, Magnum).** Rejected: large dependency and per-platform interop.
5. **Offline pictures only.** Not enough on its own; kept as the fallback.

## Decision

- The wizards show device models with our own `QQuickRhiItem` renderer in `app/gui`, drawing a glTF 2.0 mesh
  converted offline from the CAD model.
- Every model step also has a picture rendered offline from the same model; it is shown when Qt Quick runs
  without a hardware backend (software renderer) or the model fails to load.
- STEP is never loaded at runtime.

## Consequences

- New code to maintain in `app/gui` (loader, shaders, camera, highlights, label projection) with tests.
- `QRhi` is a Qt private API (`Qt6::GuiPrivate`) with limited compatibility guarantees: review the renderer at
  every Qt upgrade.
- Shaders need the Qt Shader Tools toolchain at build time (plan 0074, D2).
- A `tools/` pipeline converts STEP to glTF and renders the fallback pictures; models and pictures go to Git LFS.
