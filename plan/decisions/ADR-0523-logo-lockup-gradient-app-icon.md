# ADR-0523 — HARDWARIO logo on About and Welcome; official lockup when available; gradient only there; app icon kept

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (interview of 2026-12-14, plan [0081](../features/0081-brand-manual.md) D5, D6, D9, D11, D12).

## Context

The GUI shows no HARDWARIO logo. The manual (p9–17, p23, p72) defines logo versions (including a dark-mode version for
screens), minimum sizes, clear space, product lockups that must come from the artwork library, and where the
gradient belongs. The public logo pack is at www.hardwario.com/downloads/brand/hardwario-logo-pack.zip. Google Drive
was searched on 2026-12-14 for the HARDWARIO MONITOR lockup: only older logo JPGs were found.

## Options considered

- Places: About, Welcome, installers (About and Welcome chosen).
- Logo block: official HARDWARIO MONITOR lockup (chosen) vs. plain logo + text title.
- Files: user provides vs. downloaded logo pack (pack chosen; the agent asks before downloading).
- Gradient: About and Welcome only (chosen) / also page titles / nowhere.
- App icon: symbol with margins / stacked lockup / keep (keep chosen).

## Decision

- Settings › About and the Welcome step show the official HARDWARIO MONITOR lockup when its SVGs are in
  `app/gui/assets/brand/`. Until then they show the plain HARDWARIO logo from the pack with "HARDWARIO Monitor" as an
  Inter SemiBold title below it. The lockup is never assembled by hand.
- Primary version on light, dark-mode version on dark (reversed if the pack lacks it); at least 120 px wide; clear
  space of half the symbol height.
- A short Red → Sky gradient rule under the logo block on these two pages; no gradient elsewhere in the app.
- No installer artwork changes. The app icon of ADR-0272 is kept, although the manual (p12) shows the symbol with
  margins.

## Consequences

- Someone must request the lockup from the artwork library (ask@hardwario.com); swapping it in is a file change.
- The app icon deviates from p12 by decision.
