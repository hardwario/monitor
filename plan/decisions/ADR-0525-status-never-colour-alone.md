# ADR-0525 — Status is never shown by colour alone; warning and error text stays Ink

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (interview of 2026-12-14, plan [0081](../features/0081-brand-manual.md) D13).

## Context

The manual (p22, p26) says status colours report a state, never alone (always a disc, icon or word), messages are Ink
text on a 12 % (light) / 16 % (dark) tint, and Amber (3.8:1 on white) is never used for text. The app shows warnings
and errors as amber or red text in panels and console lines.

## Options considered

- Ink text with an amber or red marker (chosen) vs. amber text anyway (fails AA in light).

## Decision

- Panels and banners: status disc or icon + Ink text (white in dark) on the status tint.
- Console and log: warning and error lines keep the normal text colour with a coloured level marker in front.
- Chips and badges always carry a word or icon.

## Consequences

- Console rendering gains a marker column; Qt Quick tests and screenshots change.
