# ADR-0489 — Translatable labels over the wizard drawings

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D11). Amends ADR-0076 and ADR-0380.

## Context

The schematic J-Link drawings have no text (ADR-0076, ADR-0380), so testers cannot tell the board, the
connectors or pin 1 apart (Freelo 34539181). Text inside SVGs cannot be translated.

## Options considered

1. **Photos per device.** Rejected for this release: photography and per-revision upkeep.
2. **Animated drawings.** Rejected for this release.
3. **Keep the drawings; add a QML label overlay from per-image anchor files.** Chosen.

## Decision

- Each wizard drawing may have `<name>.labels.json` (label id, relative position in the viewBox); the labels'
  texts are translated strings; `Illustration.qml` draws them.
- Drawings show a pin-1 marker at the red wire.

## Consequences

- New strings: board name, header names, "pin 1", "Connect here".
- Drawing authors keep anchors in sync when they move a header.
