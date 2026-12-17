# ADR-0488 — `HComboBox` wrapper and a CHESTER-Z hint on the Choose device page

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D10). Follows ADR-0044; keeps ADR-0473.

## Context

The Device and Chip boxes are plain Material ComboBoxes: low-contrast outline, forced height, a shadowed popup
over the field (Freelo 34539163). Users do not find how to flash the CHESTER-Z module, which is a chip entry under
"STM32 chip" (ADR-0473).

## Options considered

1. **Add a CHESTER-Z Device entry.** Rejected: supersedes ADR-0473 for a naming problem.
2. **Thin `HComboBox` wrapper and a one-line hint under Device, provided by the profile registry.** Chosen.

## Decision

- `HComboBox.qml`: theme border and surface, no elevation, `Theme.controlHeight`, popup below the field.
  Used on the Choose device page now; other ComboBoxes may migrate later.
- Hint "For the CHESTER-Z module, choose STM32 chip and then CHESTER-Z." from the registry (no device knowledge
  in QML).

## Consequences

- One new translated string; layout tests for the page.
