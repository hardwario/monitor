# ADR-0473 — CHESTER-Z has its own entry in the STM32 chip list

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Matej Strnad (plan 0069, U2)
- **Supersedes in part:** ADR-0353 ("the STM32L010 value line is only named in the hint", for CHESTER-Z)

## Context

ADR-0353 lists one STM32L0 entry per category and flash size and only says "Not for STM32L010" in the hint,
because the STM32L010 shares DEV_ID and flash size with other L0 parts but has a smaller data EEPROM, so the app
cannot tell them apart. The tester (2.0.0-rc.6, 2026-12-07) could not find CHESTER-Z (STM32L010) in the list.
CHESTER-Z is a HARDWARIO product that users flash with `hio-chester-z-*.zip`.

## Options considered

1. Keep ADR-0353, point to the matching family entry in the hint and docs.
2. **A product entry "CHESTER-Z" with the real part's J-Link device name and the STM32L010's EEPROM size (chosen).**
3. Entries for every STM32L010 variant.

## Decision

Option 2. Id `chester-z`, display name "CHESTER-Z", detail with the part and flash size, J-Link device name taken
from `flash.sh` of the CHESTER-Z firmware zip. The user picks it (DEV_ID cannot distinguish it). The family
entries' hint points to the CHESTER-Z entry. Other STM32L010 boards remain covered only by the hint.

## Consequences

- One more entry in `stm32PartList` / `stm32PartMemory`; tests and docs that list the parts change.
- New translatable display and hint strings.
