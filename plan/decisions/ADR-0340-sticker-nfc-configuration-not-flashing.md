# ADR-0340 — STICKER is configured over NFC (FW 2.0 mailbox), never flashed over NFC

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Context

The request was "flash STICKER via NFC" with an ACS ACR1552 reader. The STICKER firmware (`hardwario/sticker-firmware`,
README "Firmware update & security model", v2.0.0) ships a flat image with no bootloader; the only update path is SWD
with a J-Link, and NFC DFU (`enter_dfu`) was removed on purpose (#239). NFC in FW 2.0 carries the configuration
protocol of the HARDWARIO Manager mobile app through the ST25DV04K Fast-Transfer-Mode mailbox.

## Options considered

1. Flash STICKER over J-Link in Monitor (a STICKER J-Link profile).
2. Configure STICKER over NFC from the desktop, with the Manager app as the functional and protocol reference (chosen).
3. NFC flashing after the firmware gets MCUboot (firmware work, out of this repository).

## Decision

- Monitor gets STICKER configuration over NFC with the functions of the Manager app (`~/src/manager`, docs
  `docs/mailbox.md`, `docs/app-features-en.md`): device info, commands, configuration editor, templates and batch,
  history, 1-Wire slots, LoRaWAN keys, vendor changes (change key, vendor reset) and debug tools.
- Only the FW 2.0 mailbox protocol (`config_version` 4) is supported. FW 1.4 (NDEF records, Android-only and marked
  temporary in the Manager app) is detected and reported, not served.
- Not in scope: ATELOS cloud claiming (keys come from a CSV file, ADR-0344), offline configuration of a powered-off
  unit, QR codes, and any NFC firmware update.

## Consequences

- No flashing over NFC; a STICKER J-Link profile remains a possible separate plan.
- The protocol reference is the Manager app's Dart code and the firmware sources at v2.0.0; both must be re-checked when
  the firmware bumps `config_version`.
- A device on FW 1.4 gets a clear "update over J-Link / use the mobile app" error.
