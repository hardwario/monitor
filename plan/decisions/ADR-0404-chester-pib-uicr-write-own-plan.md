# ADR-0404 — `chester app pib write` and `chester app uicr write` in their own plan

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D16)

## Context

The same py-hardwario audit found `chester app pib write` and `chester app uicr write` missing in Monitor
(`plan/0006-cli.md`: "later / no"). Plan 0057 builds a PIB encoder and a PIB write operation for nRF91. The CHESTER
commands differ: `pib write` checks the hardware variant against `https://production.hardwario.com/api/v1/product/
family/chester` (`hardwario/chester/cli/validate.py:34-53`), and both commands erase the **whole** nRF52840 UICR before
writing 128 bytes at UICR + `0x80` (`hardwario/chester/nrfjprog.py:21-35`), which also wipes NFCPINS, REGOUT0 and
APPROTECT and collides with ADR-0036's UICR rules.

## Options considered

1. **A separate plan (next free number) right after plan 0057 step 1, reusing its encoder and write operation (recommended).**
2. Include as step 1c of plan 0057.
3. Later than 2.0.0.

## Decision

Proposed: option 1. That plan decides the product-list lookup (network, cache, offline behaviour) and whether Monitor
keeps the other UICR words (read-modify-write) instead of py-hardwario's plain UICR erase.

## Consequences

- Plan 0057 stays a pure "generic Nordic" plan; the CHESTER provisioning decisions get their own review.
