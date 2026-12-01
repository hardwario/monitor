# ADR-0405 — STICKER gets a J-Link target `app` on its profile and its own J-Link tab

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended; plan [0058](../features/0058-sticker-jlink-flashing.md) D1, D2, D14, D20)

## Context

STICKER (STM32WLE5CC) can only be updated over SWD (sticker-firmware README, ADR-0340). ADR-0340 left "a STICKER
J-Link profile" as a separate plan; ADR-0345 (plan 0041) created the `sticker` profile with NFC facts and no targets.
The architecture rule is "new device support = new device profile". An NFC tab is keyed by the serial read over NFC;
a J-Link session cannot learn that serial (it lives in Zephyr NVS).

## Options considered

1. A J-Link target `app` on the existing `sticker` profile, opened in its own J-Link tab (keyed by probe) with Flash,
   Maintenance and — for debug firmware — Console; the NFC tab links to it.
2. Only a generic STM32WLE5 part in the generic STM32 device (plan 0039).
3. One STICKER tab with two transports (NFC and J-Link).
4. A Flash page inside the NFC tab.

## Decision

Proposed: option 1. The `sticker` profile gets `targets = {app}` (amends ADR-0345). The J-Link STICKER tab is an
ordinary J-Link device tab; NFC and J-Link sessions of the same unit stay independent. The target carries RTT names
for debug / provisioning firmware (console shown only when the firmware has RTT; release says it has no console). The
connection guide describes JP1 (2 × 5, 1.27 mm Cortex Debug, pin 1 VDD) with the illustration slot `sticker-swd-cable`.

## Consequences

- Only the profile can describe what must be kept (ADR-0407); the generic STM32 device cannot.
- The user switches tabs between configuration (NFC) and firmware (J-Link); links make it one click.
- Code that assumed "STICKER has no targets" (0041 / 0042) must handle one J-Link target.
