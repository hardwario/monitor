# ADR-0498 — 3D model assets: glTF ≤ 3 MB per device, per-slot view files, generated fallback pictures

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11: "≤ 3 MB per device") (plan [0074](../features/0074-wizard-3d-models.md), D3)

## Context

The renderer (ADR-0496) needs a mesh, a camera pose and highlights per wizard step, and a picture for machines
without a hardware graphics backend. CAD files are 12–31 MB.

## Options considered

1. **≤ 3 MB per device.** Chosen.
2. **≤ 10 MB per device.** Rejected: larger installer and repository for detail the wizard does not need.

## Decision

- One binary glTF 2.0 file per device, `app/gui/assets/models/<device>.glb`, at most **3 MB** (the loader
  rejects larger files and more than 120 000 vertices, 360 000 indices or 512 nodes).
- One view file per illustration slot, `app/gui/assets/wizard/<slot>.view.json`: device, camera pose, names of
  the highlighted nodes, 3D label anchors (label ids from ADR-0489).
- A `tools/` script renders the fallback `<slot>[-dark].png` (PNG: built into QtGui; the shipped Qt has no WebP plugin) and its 2D `<slot>.labels.json` from the same
  view file; the existing 2D path (`Illustration.qml`) shows them.
- `.glb` is added to `.gitattributes` (Git LFS) before the first model is committed.

## Consequences

- Models and pictures are regenerated together by one script, so they cannot drift apart.
- Decimation must keep small parts (headers, pin-1 marker) recognisable; checked visually in review.
