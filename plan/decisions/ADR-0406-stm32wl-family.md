# ADR-0406 — STM32WL as the second family of the STM32 framework, with an option-byte method

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended; plan [0058](../features/0058-sticker-jlink-flashing.md) D3, D4, D5)

## Context

Plan 0039 / ADR-0279 describe STM32 protection and identification once per family and expected further families as
"data only". The plan-0039 code is L0-shaped: it unlocks PECR, writes the RDP option word (value with its complement)
at `0x1FF80000` and launches the reload in PECR; the RDP-2 guard checks that word address; the target builder
hard-codes the L0 family, ranges and mass erase. STM32WL (STICKER's STM32WLE5CC) is L4-style: FLASH at `0x58004000`
with KEYR / OPTKEYR / SR / CR / OPTR, RDP in FLASH_OPTR bits 7:0 changed through CR.OPTSTRT and CR.OBL_LAUNCH, DEV_ID
`0x497` at `0xE0042000`, F_SIZE at `0x1FFF75E0`, erased flash `0xFF`, no data EEPROM (sources in plan 0058 F19–F23).

## Options considered

1. Family data plus an option-byte method enum (`OptionWord` for L0, `OptrRegister` for L4 / WL / G0) and a second
   sequence in `JLinkProgrammer`.
2. STICKER-only special code.
3. Let the J-Link library unsecure the chip.

## Decision

Proposed: option 1. `Stm32Protection` gains `Stm32OptionMethod`, generic register names, the erased value and an
optional data-EEPROM area; L0 values stay bit-for-bit. The RDP-2 guard covers the option word **and** the OPTR register.
`stm32Target()` takes family ranges and the default erase scope. Curated WL parts in the generic STM32 device (plan 0058 D4):
single-core STM32WLE4 / WLE5 by flash size (64 / 128 / 256 KiB) if Phase 0 confirms the J-Link names, otherwise only
256 KiB — or none (family data used only by the STICKER target), which closes the generic path to a STICKER mass
erase; dual-core WL5x are out. A generic WL chip has no storage protection and a hint to connect a STICKER as STICKER.

## Consequences

- New code (not data) in `libs/hw/jlink` and a fake-J-Link STM32WL model; the WL unlock is confirmed on a sacrificial
  unit before release.
- Future G0 / L4 families reuse the `OptrRegister` method as data.
- ADR-0279's "a new family is data only" holds again after this change.
