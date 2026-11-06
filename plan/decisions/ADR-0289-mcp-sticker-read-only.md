# ADR-0289 — MCP: read-only STICKER tools

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Decision

- MCP tools: `nfc_list_readers`, `sticker_basic_info`, `sticker_info`, `sticker_config`, `sticker_radio_state`,
  `sticker_history` (bounded page count), at the read consent level (ADR-0101). Device addressing extends ADR-0098
  with `nfc:<reader>/<serial>`.
- No write, reset, key or raw-console tools. Secret keys and vendor tokens are never accepted or returned over MCP;
  LoRaWAN key fields are redacted in MCP output. The key CSV is the one the CLI/GUI configured.

## Consequences

- Agents can inspect fleets and diagnose configuration safely; any change needs a human in the GUI or CLI.
