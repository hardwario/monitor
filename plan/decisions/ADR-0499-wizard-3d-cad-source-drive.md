# ADR-0499 — 3D model source: the CAD files on the company Google Drive

- **Status:** Superseded by ADR-0500
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11: "Use the Drive files") (plan [0074](../features/0074-wizard-3d-models.md), D5)

## Context

The renderer (ADR-0496) needs CAD models. `CHESTER-M.STEP` (2024-03) is on the company Google Drive.

## Options considered

1. **Hardware team exports a reviewed STEP per revision.** Not chosen for now.
2. **Use the Drive files as they are; we check the revision ourselves.** Chosen.

## Decision

- The first model is converted from `CHESTER-M.STEP` on Google Drive. The STEP file itself is not committed.
- The developer converting it records the source file name, Drive modification date and the board revision it
  matches in `app/gui/assets/models/README.md`, and compares it with a current CHESTER-M board before release.
- Before committing, the converted model is checked for third-party (supplier) part models that may not be
  published in the public repository; such parts are removed or replaced by plain boxes.

## Consequences

- No dependency on the hardware team, but a newer board revision is noticed only by us.
