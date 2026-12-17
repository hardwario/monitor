# ADR-0397 — Nordic families in steps, each after its own hardware check; nRF54H not supported yet

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D5a, D5b, D5c, D6, D17)

## Context

py-hardwario generates the same four commands for six families (`hardwario/device/cli.py:258`), and nRF52 / nRF91 are
the CHESTER families. For nRF51, nRF54L and nRF54H its `console` without `--device` builds a J-Link
device name that J-Link 9.84 does not know (`NRF51xxx_xxAA`, `NRF54L15_xxAA`, `NRF54H20_xxAA`), and nRF54H needs
Nordic's Secure Domain firmware for nrfjprog (pynrfjprog 10.24.2 `config.toml:52-68`). py-hardwario never selects the
nRF53 network core. Monitor's facts for nRF53 / nRF54L / nRF51 (CTRL-AP indexes, unlock, RRAM) are unverified without
boards (plan 0057, A1–A6); a wrong recover sequence can leave a chip unusable.

## Options considered

2.0.0 (D5a): **nRF52 + nRF91 only (recommended)** / all six untested / nRF52 + nRF91 + nRF53 app core if an nRF5340 DK
is available before the freeze. The user asked for generic Nordic chips in 2.0.0; the recommendation ships the two
families whose code paths and boards (CHESTER) exist and defers four.

Later families (D5b): **nRF53 app core, nRF54L, nRF51 each in a 2.0.x / 2.1 release after its own Phase 0 and HIL
(recommended)** / all three together in 2.1 / never.

nRF54H (D5c): **group registered, answers `target.family_not_supported` (recommended)** / implement with J-Link only /
leave the group out.

nRF53 network core: **application core only, as py-hardwario (recommended)** / `--core app|net` / a family
`nrf53net`.

Hardware: **CHESTER (nRF52840 + nRF9151), one more nRF52 part (DK), an nRF9160 / nRF9161 board if available; step 2:
nRF5340 DK, nRF54L15 DK, nRF51 DK (recommended)**.

## Decision

Proposed: the recommended options, application core only, hardware as listed. A family ships only when its Phase 0 and HIL pass.

## Consequences

- 2.0.0 covers what py-hardwario users really use; the rest is visible as a clear "not supported yet" error.
- nRF54H needs its own plan if HARDWARIO ever needs it.
- The roadmap gets one row per step-2 family.
