# ADR-0491 — One page structure for Application, LTE and LoRaWAN flashing

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D14). Amends ADR-0233, ADR-0234 and ADR-0352.

## Context

Application firmware is chosen on the page, LTE firmware inside its wizard, LoRaWAN firmware on the page with
radios; the steps differ per kind (Freelo 34539662).

## Options considered

1. **Keep per-kind structure.** Rejected.
2. **Same steps for all kinds: 1 what, 2 firmware (same source card), 3 options, Flash; wizards keep only cable
   moves and the run.** Chosen.

## Decision

- Step 2 is the same source card for every kind, with the designated firmware as default where one exists.
- The LTE wizard takes the source chosen on the page and no longer asks for it.

## Consequences

- The largest change of plan 0073; candidate to split off if the release is at risk.
- `LteUpdateStep.qml` and the LTE wizard's own source model go away.
