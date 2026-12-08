# ADR-0400 — `device nrf91 pib write`: py-hardwario's sequence with a confirmation; prompts only in a terminal

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D10, D11)

## Context

py-hardwario 1.7.2 `device nrf91 pib write` (`hardwario/device/cli.py:194-228`, `device/nrfjprog.py:192-208`):
recover (erases the chip), program `nrf91_disable_ap_protect.hex`, reset + halt, write 128 bytes (PIB v2, nrf layout)
at UICR + `0x108` (UICR OTP, written without erase), reset, go / halt. Options prompt when missing; defaults
`HARDWARIO`, `NRF91`, '', `R0.1`, serial number required, '' claim token → random 32-hex token, `123456`. No
confirmation although the application is erased. Monitor has a PIB decoder only (`libs/device/pib.h`). The CLI is
non-interactive without a terminal (`plan/0006-cli.md` principle 7).

## Options considered

Sequence: **as py-hardwario, with a confirmation (`--yes`) because the app is erased (recommended)** / write without
recover when the PIB area is blank, recover only with `--recover`.

Input: **prompts in a terminal with py-hardwario's defaults; without a terminal or with `--json` the flags, with
`--serial-number` required (recommended)** / flags only.

## Decision

Proposed: both recommended options. Validation rules and texts follow `hardwario/common/pib.py`; the claim token is
generated from the system CSPRNG. The encoder and the write operation live in `libs/device` and are reused by the
separate CHESTER plan of ADR-0404 (`chester app pib write`).

## Consequences

- Production scripts need `--yes` (one deliberate deviation, listed in 0006).
- Phase 0 must prove the OTP write through the J-Link flash loader (A10).
