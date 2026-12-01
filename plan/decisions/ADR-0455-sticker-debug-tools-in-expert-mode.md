# ADR-0455 — STICKER debug tools are shown in Expert mode (no "Advanced tools" toggle)

- **Status:** Accepted (amends ADR-0351)
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01, "Expert mode only"; plan [0042](../features/0042-sticker-nfc-gui-core.md), amendment 2026-12-01)

## Context

ADR-0351 (2026-11-06) put the STICKER debug tools of the GUI (raw NFC console, re-arm claim, write claim code) behind a
toggle Settings → STICKER → "Advanced tools" (`sticker/advancedTools`). Plan 0045 (ADR-0359, ADR-0360, 2026-11-12)
then introduced the user modes Basic / Advanced / Expert and removed the comparable switch "Show expert maintenance
actions" in favour of Expert mode.

## Options considered

1. Expert mode only, no separate toggle.
2. Advanced and Expert mode, no separate toggle.
3. Keep the toggle of ADR-0351.

## Decision

Option 1. The debug tools of plan 0043 are shown in **Expert mode** only. The setting `sticker/advancedTools` and the
toggle are not created. The CLI rule of ADR-0351 (`--yes` for the debug commands) is unchanged.

## Consequences

- One concept instead of two, as ADR-0360. Settings → STICKER holds only the key file (and the templates folder,
  plan 0043).
- Plan 0042 goal 3 and plan 0043 goal 8 / step 1 read "Expert mode" where they say "Advanced tools".
