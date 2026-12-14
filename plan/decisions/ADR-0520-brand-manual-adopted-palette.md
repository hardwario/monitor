# ADR-0520 — HARDWARIO brand manual HBG.261028.01 adopted; brand palette in both themes

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (interview of 2026-12-14, plan [0081](../features/0081-brand-manual.md) D1, D2, D8). Supersedes the palette values of ADR-0047; the theme mechanism of ADR-0047 (Light / Dark / System,
  WCAG AA) stays.

## Context

ADR-0047 chose a proposed palette because no brand guide existed (open question 16). The brand manual HBG.261028.01
revision 1 (October 28, 2026) now defines the core palette, neutrals, status colours and a dark-mode proposal.
It is still a draft; dark mode, the info status and motion are marked PROPOSAL.

## Options considered

- Adopt everything now, keep values in one place (chosen).
- Adopt only the approved light values; keep the current dark theme.
- Wait for the manual's approval.

## Decision

- The manual governs the GUI, the CLI's human-readable text and the docs. The plan covers colours and themes, logo,
  UI icons and fonts, and writing style (ADR-0521 to ADR-0526), all in release 2.1.
- `Theme.qml` uses only brand values: light Ink `#252532` on White / Panel `#F5F5F5`, Blue `#016AD4` accent,
  Hairline `#DCDCDC`; dark ground `#16161D`, Ink surfaces, Sky `#009CFA` accent, light gray `#D1D5DB` secondary
  text; brand status colours for both themes. The full token table is in plan 0081 and `plan/gui/design-system.md`.
- Red means failure only; it is never the accent, selection or highlight.
- Values the manual does not give (selection, find highlight, hover / pressed / focus) are tints of brand colours and
  are marked "not from the manual".
- WCAG AA (4.5:1) stays mandatory and is checked by a test.

## Consequences

- The app matches HARDWARIO material; a new manual revision changes values in `Theme.qml` only.
- Every screen looks different; docs screenshots must be regenerated.
- Plans written after this one follow the manual.
