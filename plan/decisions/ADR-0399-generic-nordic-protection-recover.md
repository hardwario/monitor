# ADR-0399 — Generic Nordic chips: recover on request; UICR "debug open" after erase-all and recover

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D8, D9)

## Context

py-hardwario's `device` commands have no recover and no protection handling; a protected chip fails inside nrfjprog.
Only `device nrf91 pib write` recovers (`hardwario/device/cli.py:219-223`). Monitor has recover with confirmation for
CHESTER (ADR-0038, ADR-0039). Newer Nordic chips (nRF52840 rev 3, nRF5340, nRF91x1) are expected to re-enable APPROTECT at reset
unless UICR APPROTECT says "unprotected" and firmware opens the port (plan 0057 assumption A7, checked in P0.4). nrfjprog's CLI writes UICR APPROTECT after erasing such
chips (pynrfjprog 10.24.2 `config.toml:73-85`, `write_uicr_approtect = true`); whether the DLL used by py-hardwario does
is unverified. Values (nrfx MDK 8.76.1): nRF52840 / nRF52833 `0x10001208`: `HwDisabled = 0x5A` for hardware + software controlled
devices, `Disabled = 0xFF` for hardware-only devices; which nRF52 revisions are hardened is the MDK's
`nrf52_configuration_249()` table (FICR `0x10000130` / `0x10000134`). nRF5340 app / nRF9120 die `0x00FF8000 =
0x50FA50FA`; nRF9160 and nRF54L "unprotected" equal the erased value. On a non-hardened nRF52, `0x5A` probably
enables protection (assumption A11).

## Options considered

Protected chip: **detect, offer `recover` with the ADR-0038 confirmation, never automatic (recommended)** / report
only (py-hardwario).

After erase-all / recover: **write the part's UICR "debug open" word only on hardened revisions (revision table as
data), confirmed in Phase 0 (recommended)** / nothing / a per-family unlock image (only nRF91 has one).

CHESTER targets (D9b): **unchanged by this decision (recommended)** / the same word for `chester app`.

## Decision

Proposed: the recommended options. The nRF91 disable-AP image of ADR-0039 stays for nRF91 recover. Nothing is written
on non-hardened revisions.

## Consequences

- A recovered or fully erased chip stays reachable at least until firmware runs; the docs explain that firmware must
  also keep the port open on hardened chips.
- `recover` is a Monitor addition to py-hardwario's `device` tree (deviation listed in 0006).
- Wrong data could lock a chip until the next recover (recoverable, not permanent); Phase 0 confirms each value.
