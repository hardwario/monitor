# ADR-0492 — Firmware choice remembered per flash kind

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D15). Amends ADR-0055 and plan 0006 D1.

## Context

One firmware source is shared by all kinds: a file chosen for Application firmware shows up on the LoRaWAN card
with a "not LoRaWAN firmware" warning, and the recommended lora-modem is not selected (Freelo 34539727).

## Options considered

1. **Clear the choice on every kind change.** Rejected: switching back loses the user's file.
2. **One source and radio choice per kind; designated firmware by default.** Chosen.

## Decision

- Each kind keeps its own loaded source and radio choice while the tab is open.
- [Switch] on a wrong-kind hint still moves the file to the suggested kind.

## Consequences

- Bounded per-kind storage in `FirmwareSourceViewModel`; tests for switching back and forth.
