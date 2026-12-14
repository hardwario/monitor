# ADR-0522 — Fonts: Inter 400 / 600 / 700 and Roboto Mono

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (interview of 2026-12-14, plan [0081](../features/0081-brand-manual.md) D4). Amends ADR-0048 (JetBrains Mono replaced, Inter weights changed).

## Context

ADR-0048 bundles Inter (Regular, Medium, SemiBold) and JetBrains Mono. The brand manual (p28) uses Inter only, in
Regular 400, Semibold 600 and Bold 700, and Roboto Mono for codes, serial numbers and source code.

## Options considered

- Roboto Mono for the console and log (chosen) vs. keeping JetBrains Mono because consoles are not covered.

## Decision

- Bundled fonts: Inter Regular, SemiBold, Bold; Roboto Mono Regular and Bold. Inter Medium and JetBrains Mono are
  removed. Pinned versions with SHA-256, Git LFS, OFL / Apache-2.0 licence files.
- Roboto Mono is used for the console, log, serial numbers, addresses and hex values. The user's console font size
  setting stays.
- Line height at least 1.4 for text, 1.3 for titles; capitals only for short Bold labels with 0.07 em tracking; no
  italics for emphasis.

## Consequences

- Console text width changes slightly; layout tests are re-run.
