# ADR-0521 — Lucide replaces Material Symbols for UI icons

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (interview of 2026-12-14, plan [0081](../features/0081-brand-manual.md) D3). Supersedes ADR-0060.

## Context

ADR-0060 chose Google Material Symbols Outlined. The brand manual (p36) allows only Lucide icons: outline, 24 px grid,
2 px stroke, one colour (Navy `#06367A`, White on dark), sizes 16 / 24 / 32 px, never mixed with another set.

## Options considered

- Switch every icon to Lucide (chosen).
- Keep Material Symbols and record a deviation.

## Decision

- All UI icons come from Lucide (ISC licence), pinned to one release, with a Material → Lucide mapping table in
  `app/gui/assets/icons/README.md`.
- One colour per icon: Navy (light) / White (dark); the fill's text colour on filled buttons; muted when disabled; the
  status colour for status icons. Never multicolour, filled or gradient.
- An icon without a Lucide counterpart is a stop-and-ask item; no other set is mixed in.

## Consequences

- About a hundred SVGs change; `Icon.qml` must recolour strokes. Licence files and third-party notices change.
