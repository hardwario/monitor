# ADR-0500 — CHESTER-M 3D model built from the carrier CAD, the docs layout and photos

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11: "can't you model it by photos? And make it colorful as CHESTER is in
  real life please") (plan [0074](../features/0074-wizard-3d-models.md)). Supersedes ADR-0499.

## Context

`CHESTER-M.STEP` on Google Drive (2024-03) has the board outline, mounting holes, terminal blocks, JST connectors
and supercapacitors, but a blank board without the APP / LTE / LRW SWD headers, modules or markings. No other
CHESTER-M CAD model exists on Drive. docs.hardwario.com has a to-scale top layout of CHESTER-M R3.4 (connector
names, pin-1 dots) and a photo of the board in its enclosure.

## Options considered

1. **Wait for a PCB-tool STEP export from the hardware team.** Not chosen.
2. **Move phase 1 to 2.1.** Not chosen.
3. **Build the model from the STEP outline, the R3.4 docs layout and photos.** Chosen.

## Decision

- Geometry: board outline and holes from `CHESTER-M.STEP`; every part position measured on the R3.4 top layout
  (`documentation-top-*.png` on docs.hardwario.com, same 93 × 133 mm outline). Parts missing in the STEP (SWD
  headers 2 × 5 1.27 mm, modules with shields, battery holder and cell, button, LED, antenna connector) are simple
  geometry of our own.
- Vendor CAD geometry (JST, Phoenix, TE) is not published: those parts are rebuilt as our own simplified geometry
  at the same size and position.
- Look: colours as on the real board (photo on docs.hardwario.com): orange board, white silkscreen from the
  layout as a texture (connector names, pin-1 dots), green terminal blocks, white JST connectors, dark blue
  supercapacitors, black battery holder, metal shields. No third-party logos (e.g. on the battery cell).
- The model shows hardware revision R3.4; `tools/models/README.md` names the sources and their dates.

## Consequences

- Positions are as exact as the layout drawing; a tester compares the pictures with a real R3.4 board.
- A later PCB-tool export can replace the hand-built parts without changing the view files' format.
