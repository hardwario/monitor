# ADR-0349 — STICKER NFC is delivered by three plans

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Decision

- [0041](../features/0041-sticker-nfc-backend-cli.md): backend (PC/SC adapter, crypto, codec, mailbox session, keys
  CSV, all operations, templates/batch file formats), CLI, MCP, Doctor.
- [0042](../features/0042-sticker-nfc-gui-core.md): GUI core (NFC transport, STICKER tab, Info, Commands,
  Configuration editor, key CSV setting).
- [0043](../features/0043-sticker-nfc-gui-tools.md): GUI tools (templates and batch, history, 1-Wire slots, LoRaWAN
  keys, vendor changes, debug tools).
- One ADR set (ADR-0340–ADR-0351). Each plan is approved separately; 0042 and 0043 depend on 0041.
- Platforms: Linux, Windows and macOS from the first release; hardware-in-the-loop tests on Linux with the ACR1552,
  Windows and macOS checked by hand.
