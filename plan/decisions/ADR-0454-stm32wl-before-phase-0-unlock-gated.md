# ADR-0454 — STICKER over J-Link is built on the fake before the hardware spike; the STM32WL unlock stays off

- **Status:** Accepted
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01, "Yes, unlock gated"; plan [0058](../features/0058-sticker-jlink-flashing.md), amendment 2026-12-01, D23)

## Context

Plan 0058 puts its hardware spike (Phase 0, ten steps, one on a sacrificial unit) before the implementation. No
hardware session is planned yet, and agents must not use hardware. The STM32WL option-byte sequence (RDP 1 → 0) comes
from an L4 header and an OpenOCD table, not from the reference manual (plan 0058 U2); a wrong sequence can brick a chip.

## Options considered

1. Build phases A–C against the fake J-Link now; the unlock of real STM32WL chips stays switched off until Phase 0
   step P0.4 confirms the sequence.
2. Build everything including a working unlock; Phase 0 verifies it later.
3. Wait with plan 0058 until Phase 0 is done.

## Decision

Option 1.

- `Stm32Protection` gets `unlockVerified` (STM32L0 `true`, STM32WL `false`). The option-byte sequence for STM32WL is
  implemented in `JLinkProgrammer` and tested on the fake J-Link, but the device layer refuses the unlock operation
  on a family with `unlockVerified == false` with the new error `target.unlock_not_available` ("Unlocking this chip is
  not available yet." / "The unlock procedure for STM32WL chips has not been verified on hardware." / "Contact
  HARDWARIO support."). The GUI does not show **Unlock** for such a target; `hwio sticker app unlock` and `hwio stm32
  unlock` return the error; `target.protected` on such a chip does not offer the unlock.
- Tests of the device-layer unlock path for STM32WL use a test-only profile with `unlockVerified = true`.
- Setting the flag to `true` is a one-line change made together with the P0.4 record in plan 0058.
- Everything else that Phase 0 was to confirm is built from the plan's documented assumption or its stated fallback
  and listed in the plan as "unverified until Phase 0": only the 256 KiB generic part (D4 fallback), connect under
  reset as `Fallback` (P0.3), RTT buffer names `Terminal` / `Logger` (P0.6), the reset after flashing (P0.7),
  automatic SWD speed (P0.8), the 60 s wake window (P0.10), the range erase by programming `0xFF` (P0.5).
- No release ships plan 0058 before Phase 0 and Phase D are done.

## Consequences

- The software is ready when the hardware session happens; that session then only confirms or corrects data.
- An RDP level 1 STICKER cannot be unlocked with Monitor until P0.4 (production units are expected at level 0, D12).
