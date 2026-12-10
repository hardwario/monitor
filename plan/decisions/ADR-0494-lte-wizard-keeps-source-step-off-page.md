# ADR-0494 — The LTE update wizard keeps its source step when opened away from the Flash page

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: answers "Wizard keeps source step" and "Hide Halt, no UICR block")
  (plan [0073](../features/0073-test-feedback-2026-12-09.md), D19, D20). Amends ADR-0491.

## Context

ADR-0491 moves the LTE firmware choice onto the Flash page and removes the wizard's source step. Implementation
found ten other openers of the `lte-update` wizard: the connector banner, troubleshooting topics and wizard, the
Flash wizard hand-off, the connect wizard, `hwio::Error` (`WizardId::LteUpdate`), the launcher and the remote
unattended start (ADR-0363/0368). They have no page source. On the page, LTE gets neither Halt nor the UICR check
from the LTE procedure.

## Options considered

1. **The wizard keeps its source step; it skips it only when started from the Flash page with a ready source.**
   Chosen.
2. **Every opener switches to the Flash page with LTE selected; the step is removed.** Rejected: ten entry points
   and the remote unattended flow change, high risk for one RC.
3. **Move F5 to a later RC.** Rejected.

## Decision

- Started from the Flash page with a ready LTE source, the wizard takes that source and skips its source step;
  the steps after it (cable moves, run) are the same.
- Started from anywhere else, the wizard shows its source step as today. `LteUpdateStep.qml` and the wizard's own
  source model stay.
- The remote unattended start keeps its own source and never changes the page's per-kind choice (ADR-0492).
- On the Flash page with kind LTE, Halt is hidden, and the UICR check in `cannotFlashReason` does not block LTE
  (today's behaviour of the LTE procedure).
- The page offers no "Allow UICR" option for LTE; an LTE image that writes the UICR is started from the page with
  `allowUicr` off. Only the wizard's own source step can allow it (Matej Strnad, 2026-12-10: "No, keep it off";
  plan 0073 D21).

## Consequences

- The Flash page shows the same 1 What → 2 Firmware → 3 Flash steps for all kinds (ADR-0491's goal).
- Two ways into the LTE source remain (page and wizard); both use the same source card component.
- Tests for the wizard's step list change only for the Flash-page start.
