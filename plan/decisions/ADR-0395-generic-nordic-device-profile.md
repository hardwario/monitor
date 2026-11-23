# ADR-0395 — Generic Nordic device: one profile, family targets, part from FICR

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D1–D3)

## Context

py-hardwario 1.7.2 has `hardwario device nrf51|nrf52|nrf53|nrf54h|nrf54l|nrf91` (`hardwario/device/cli.py:258`). The
user wants Monitor to do everything py-hardwario does (2026-11-23). Monitor describes devices as compiled-in profiles
(ADR-0032); plan 0039 added a generic STM32 device with one target per curated part (ADR-0274, ADR-0275). Nordic parts
of one family share the FICR layout and the CTRL-AP; they differ in flash / RAM size and J-Link device name (J-Link
9.84 device list: nRF52805 … nRF52840 from 192 KiB to 1 MiB). Monitor already identifies the exact part from FICR and
reconnects with that part's J-Link name (`identifyTarget`, CHESTER `lte`).

## Options considered

1. **One profile `nrf` ("Nordic chip"), one target per family, the exact part from FICR with per-part memory and J-Link
   name (recommended).**
2. One profile per family (six entries in Add device).
3. Extra targets on the CHESTER profile.
4. One target per part (as STM32): 20+ entries; the user must know the part number.

Unknown part of a matching family: (a) **refuse with `target.unknown_part` and the raw part number (recommended)**;
(b) accept with the family's largest memory and a generic J-Link name.

## Decision

Proposed: option 1 with (a). `ChipPart` gets optional `flash` / `ram`; the target's ranges are the largest part's and
are used only for checks before the identify. The family data (FICR, CTRL-AP) are defined once and shared with
CHESTER. `nrf54h` is a registered target without support (ADR-0397).

## Consequences

- Adding a part = one table row; adding a family = one target + its Phase 0 data.
- The user never types a part number; a new Nordic part needs a Monitor update (clear error until then).
- The GUI and MCP must stop keying behaviour on the target ids `app` / `lte` (modem update → `modemFirmware` flag).
