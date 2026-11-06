# ADR-0288 — CLI: `hwio sticker …` and `hwio nfc …`

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Decision

- `hwio nfc readers` (list, `--json`), `hwio nfc console` (raw ISO 15693 / ST25DV frames, lock commands 0x22,
  0x28, 0x2A refused, ADR-0293).
- `hwio sticker …` for the device: `info`, `basic-info`, `claim-info`, `config get|set|export|import`,
  `param get`, `radio-state`, `history`, `w1 scan|slots`, `lrw-keys`, `command <name>` (sample, clock-sync,
  join, save, reboot, reset-counters, calibration, device-reset, lrw-reset, factory-reset, buzzer, claim-active),
  `set-key`, `vendor-reset`, `template …`, `batch …`.
- Common options: `--reader NAME` (default: the only reader with a tag), `--keys FILE` / `$HWIO_STICKER_KEYS`,
  `--serial N` (refuse if another tag is on the reader), `--wait SECONDS` for a tag, `--json` (ADR-0026).
- Destructive commands need `--yes` or an interactive confirmation (ADR-0038/0153). Exit codes come from the error
  category (ADR-0024). English only. The CLI holds no logic (every operation is a `libs/sticker` call).

## Consequences

- Scripts can provision and audit STICKERs without the GUI; the same operations are the MCP tool backends.
