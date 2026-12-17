# ADR-0495 — Compact log search bar when it is narrow

- **Status:** Accepted
- **Date:** 2026-12-10
- **Decided by:** Matej Strnad (2026-12-10: "Compact bar when narrow") (plan
  [0073](../features/0073-test-feedback-2026-12-09.md), S7, D22). Amends ADR-0379.

## Context

With the shell and log side by side (window about 1000–1200 px) the log search bar has 504 px for its row. Its
parts that never shrink (Search | Filter, ↑ ↓ ×, the D I W E H chips, the active-filter ✕, the gaps and the field's
120 px minimum) need 511–524 px depending on the language, so the ✕ ends past the bar in German and Slovak and
only the right margin hides it in Czech and Polish. Inside the field, Aa / .* and the two counts need about
190–230 px, so they overlap ↑ ↓ in every language, slightly even at 1280 px.

## Options considered

1. **Compact bar when narrow: Aa and .* move into a small ⋯ menu, the counts elide.** Chosen.
2. **Stack the panes up to about 1200 px.** Rejected: changes the console layout and leaves the overlap at 1280 px.
3. **Icon-only Search | Filter switch.** Rejected: hides the mode labels and does not fix the field.

## Decision

- The bar switches to a compact form when its contents do not fit, decided from the measured implicit widths,
  not from a window width or a language: Aa (match case) and .* (regular expression) move into one ⋯ button with
  a menu of two checkable items; the button shows its state (accent) when either option is on.
- `matchCount` and `filterCount` shrink and elide ("…") with their full text in the tooltip and accessible name.
- ADR-0379 still holds: one row, never wraps, the field takes the remaining width, the height never changes.
  Ctrl+F, Enter / Shift+Enter and the ↑ ↓ buttons are unchanged.
- No item of the bar is drawn outside the bar or over another item, in every shipped language, at 960, 1099 and
  1280 px.

## Consequences

- One new translatable string (the ⋯ button's name), translated in all languages before the release.
- `tst_console.qml` checks the bar per language and the field's children inside the field box.
