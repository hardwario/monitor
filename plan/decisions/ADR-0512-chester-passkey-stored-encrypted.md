# ADR-0512 — The CHESTER Bluetooth passkey may be stored, encrypted, in the device database

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11, plan [0075](../features/0075-saved-chesters-device-database.md) D2, D9–D12,
  D17, D19). Supersedes the "the app never stores passkeys" part of ADR-0084 and ADR-0471; amends ADR-0186 (device
  secrets kept out of files) and ADR-0464 (the master key also protects CHESTER passkeys).

## Context

Pairing a CHESTER on a new computer, after a lost bond or in a batch (plan 0076) needs its passkey. The user wants it
saved so that "pairing / connecting needs no typing", never shown again and never sent over MCP.

## Decision

- The passkey of a **saved** CHESTER (ADR-0511) is sealed with 0068's `KeyVault` (AES-256-GCM, master key in the OS
  keychain), AAD format 2 with the device type, so a CHESTER ciphertext never opens as a STICKER key with the same serial.
- Sources (D10), all behind a switch "Save Bluetooth passkeys" (default on): `ble passkey` of `info show`, a passkey
  typed after a successful pairing, Set passkey…, CSV import, an accepted `ble config passkey`. Non-numeric values are
  not saved (D12).
- Use (D11): on Linux the app's BlueZ agent is answered with the saved passkey (one try per connect; on failure the
  row is marked "did not work" and the dialog appears next time, D12). Windows and macOS pair as today; their system
  dialog cannot be answered. Own Windows pairing (WinRT custom pairing) may follow as a separate plan.
- Never shown again; never in QML, models, logs, `--json`, MCP, console files or the diagnostics report. CSV export
  includes passkeys only when the user ticks "With passkeys (plain text)" at that export (D9).
- MCP has no access to the database, and `read_pib` stops returning `ble_passkey` in MCP replies (D17).
- The Bluetooth address is kept locally, on the page and in the CSV; never in MCP, logs above debug or the diagnostics
  report; macOS per-computer ids are never exported (D19).

## Consequences

- "No typing" holds on Linux only for now.
- Every place that says the passkey is never stored (`types.h:72-74`, `bluetooth.md` docs) is updated.
- The passkey is still readable on the device itself (`info show`); this protects the stored copy only.
