# ADR-0410 — STICKER reachability (Stop2), recovery hint and guidance from the NFC side

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended; plan [0058](../features/0058-sticker-jlink-flashing.md) D13, D17, D18)

## Context

STICKER release firmware sleeps in Stop2 and does not answer on SWD; HARDWARIO's bench retries for minutes and asks
for a power cycle ("NRST is not wired" on the bench, while the schematic routes RESET to JP1 pin 10). With the probe
attached the unit cannot sleep. A unit on FW 1.4 gets 0041's `sticker.legacy_firmware` error, which already says
"update over J-Link". A 1.4 → 2.0 update keeps keys but resets some settings, restarts the history, leaves the old NFC
records and allows no downgrade.

## Options considered

1. Connect under reset when Phase 0 shows RESET is wired, then a guided "reinsert the battery" retry (60 s GUI,
   bounded CLI option); after flashing, "disconnect the J-Link and reinsert the battery"; the same text as the
   hung-firmware recovery hint; NFC-side buttons / links into Connect via J-Link with STICKER preselected; a docs
   checklist for 1.4 → 2.0 linked from the Flash card.
2. Only the guided retry.
3. Only an error text.

## Decision

Proposed: option 1 (option 2 if RESET is not wired).

## Consequences

- New profile fields (`connectUnderReset`, `wakeRetry`) and a `WaitingForWake` phase; only STICKER uses them today.
- The 1.4 guidance is documentation, because Monitor cannot read the previous firmware version over SWD.
