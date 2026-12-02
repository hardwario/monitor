# HARDWARIO Monitor documentation

HARDWARIO Monitor is the console, log and flashing tool for HARDWARIO CHESTER devices: a desktop app
(`hwio-monitor`) and a command-line tool (`hwio`) for Windows, macOS and Linux. It talks to the device over a SEGGER
J-Link probe and over Bluetooth LE, and configures HARDWARIO STICKER over an NFC reader.

Other languages: [Čeština](../cs/index.md) · [Deutsch](../de/index.md) · [Slovenčina](../sk/index.md) ·
[Polski](../pl/index.md)

## User guide

1. [Installing](install.md): packages, SEGGER J-Link Software, nRF Util, USB access on Linux
2. [Getting started](getting-started.md): connecting a CHESTER, tabs, settings, help
3. [Console](console.md): shell and log, search and filter, history, batch files, console files
4. [Flashing](flashing.md): application and LTE firmware, catalog IDs, UICR, erase, recover
5. [Bluetooth LE](bluetooth.md): the console over Bluetooth, pairing
6. [Remote support](remote-support.md): sharing the console with HARDWARIO Support, joining a session
7. [STICKER over NFC](sticker-nfc.md): configure STICKER through an NFC reader, tools and templates, the key file
   (available from HARDWARIO Monitor 2.1)
8. [Updating STICKER firmware](sticker-firmware.md): flashing STICKER over J-Link, updating from firmware 1.4
   (available from HARDWARIO Monitor 2.1)
9. [Troubleshooting](troubleshooting.md): common problems and every error code
10. [Privacy and stored data](privacy.md): update check, diagnostic report, where data is stored

## Reference (English only)

- [Command line](cli.md): every `hwio` command, JSON output, exit codes
- [Migrating from py-hardwario](cli-migration.md): `hardwario` → `hwio`
- [MCP server](mcp.md): `hwio mcp` for AI assistants

This documentation describes HARDWARIO Monitor 2.0.
