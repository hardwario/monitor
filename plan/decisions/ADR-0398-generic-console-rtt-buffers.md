# ADR-0398 — Generic console: RTT buffers by name, falling back to buffers 0 / 1

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D7)

## Context

Monitor resolves RTT buffers by name (`Terminal`, `Logger`; ADR-0034, `RttNames` in `rtt_channel.h`). py-hardwario's
`device … console` passes no buffer names to rttt, so rttt uses buffer 0 as the shell and buffer 1 as logs
(`hardwario/device/cli.py:116-118`; rttt 1.11.0 `connectors/pylink_rtt.py:16`). Zephyr is expected to name buffer 0 `Terminal` and
non-HARDWARIO firmware to have no `Logger` (plan 0057 assumption A12, checked in P0.5); other firmware may have
unnamed buffers.

## Options considered

1. **Names first; when no buffer has the name, buffer 0 (terminal) and 1 (logs, optional) if their size is non-zero;
   logged (recommended).**
2. Names only.
3. Indexes only (exact rttt behaviour).

## Decision

Proposed: option 1, only for the `nrf` profile; CHESTER targets keep names only.

## Consequences

- Any Zephyr or SEGGER-RTT firmware gets a console, as in py-hardwario.
- `RttNames` gains optional index fallbacks; tests on the fake J-Link cover both paths.
