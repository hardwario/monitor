# ADR-0396 — CLI `hwio device <family> …` as in py-hardwario

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D4, D18)

## Context

The CLI is a drop-in replacement for py-hardwario's `hardwario` command (ADR-0017, `plan/0006-cli.md`). py-hardwario
1.7.2 names the commands `hardwario device <family> flash|erase|reset|console`, plus `pib read|write` and
`modem-flash` for nRF91, with group options `-n/--jlink-sn` and `--jlink-speed` (`hardwario/device/cli.py:237-253`).
The STM32 CLI (ADR-0277) is `hwio stm32 … --chip ID`, but STM32 had no py-hardwario counterpart.

## Options considered

1. **`hwio device <family> …` with py-hardwario's subcommand and option names (recommended).**
2. `hwio <family> …` (shorter, not compatible).
3. `hwio nordic --family F …` (parallel to `hwio stm32 --chip`, not compatible).

## Decision

Proposed: option 1. All six family groups are registered; a family not shipped yet answers
`target.family_not_supported` (exit 6). Monitor additions (D18) follow the `chester` commands: `recover`, `command`,
the target operations, `nrf91 uicr read`, `--json`, `--yes`. Deliberate deviations (listed in `plan/0006-cli.md`): `erase --all`, `recover` and
`pib write` ask for confirmation / `--yes` (ADR-0038); UICR records need `--allow-uicr` (ADR-0036); automatic J-Link
speed (ADR-0090); no `--mcp*` console options.

## Consequences

- Existing py-hardwario scripts for these commands keep working with the executable renamed (`hwio`).
- The CLI compatibility snapshot (plan 0017) grows by the `device` tree.
- `hwio stm32` and `hwio device` stay two forms; a later alias `hwio device stm32` is possible without breaking either.
