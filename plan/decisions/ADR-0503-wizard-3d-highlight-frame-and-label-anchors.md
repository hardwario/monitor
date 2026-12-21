# ADR-0503 — Wizard 3D view: highlight frame on the board, "Connect here" next to the frame

- **Status:** Accepted
- **Date:** 2026-12-21
- **Decided by:** Matej Strnad (2026-12-21: "Fix the cable view", then "Approve both" for the label placement and
  the plan's Highlight paragraph) (plan [0074](../features/0074-wizard-3d-models.md), D12). Amends ADR-0496 (how
  the renderer highlights) and the CHESTER cable label anchors of ADR-0501.

## Context

S4 screenshots showed that the 3D view did not mark the J-Link connector: the header was tinted, but the plugged
flat cable (ADR-0501) covers it. The phase 1 pictures mark it with a flat frame on the board that
`tools/models/render_views.py` adds. The "Connect here" anchor of all three cable slots lay about 10 mm inboard
of the header (on the push button for APP, on the module for LTE and LRW). The 3D view also showed the cable of
a header in views that do not highlight it (for example Power).

## Options considered

1. **The 3D view applies the same scene rules as the picture** (`view_scene.h`): a frame in the highlight colour
   on the board around the highlighted nodes (1.5 mm out, 0.5 mm wide), the cable of a header only in the view
   that highlights that header; "Connect here" anchored next to the frame. Chosen.
2. **Label on the header itself.** Rejected: it hides the plug and the white dot the step text refers to.
3. **Tint only the header (as before).** Rejected: invisible under the cable.

## Decision

- 3D view and picture show the same scene for a slot: highlight frame on the board, cable only where the
  header is highlighted.
- "Connect here" sits next to the frame: below it for APP, past the board edge under the cable for LTE and LRW.
  `wizard_test` checks that every 3D anchor lands where the picture's label is.
- The model view uses the picture's 16:9 rectangle, so both have the same framing; the shared `view.json`
  cameras are unchanged.

## Consequences

- New pure function `view_scene` with unit tests; `ModelView` draws the frame from its own small buffer.
- The three cable `labels.json` files changed; the PNGs are unchanged.
