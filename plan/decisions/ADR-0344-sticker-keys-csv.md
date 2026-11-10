# ADR-0344 — STICKER secret keys and vendor tokens come from a CSV file; new keys are written back atomically

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Context

Encrypted commands need the per-device 128-bit secret key (owner channel) and, for vendor operations, the vendor
token. They are random values from factory provisioning. The Manager app imports them from a CSV
(`serial,name,secret_key,vendor_key,tags`) among other sources and keeps them in secure storage.

## Options considered

1. Typed per session. 2. CSV file, read-only. 3. CSV file, written back when Monitor creates a key (chosen).
4. Own key store in the OS keychain.

## Decision

- Format = the Manager app's (`sticker_inventory_csv.dart`): comma, RFC 4180 quoting, LF/CRLF, case-insensitive
  header; `serial` (decimal uint32 > 0) required; `name`, `secret_key`, `vendor_key` (32 hex digits, `0x`,
  spaces, `:` and `-` tolerated), `tags` (`;`-separated) optional; bad / duplicate rows skipped with a warning;
  an all-zero secret key is dropped. Bounded: ≤ 100 000 rows, ≤ 16 MiB file.
- The GUI remembers the chosen CSV path in settings (the path only); the CLI takes `--keys FILE` or
  `$HWIO_STICKER_KEYS`. Keys are matched by the decimal serial from `get_basic_info`.
- Keys are held only in memory (`SecretKey`: fixed 16 B, zeroised on destruction, no formatter, redacted in logs,
  diagnostics reports and MCP). They are never written anywhere except the CSV itself.
- Change secret key / vendor reset: Monitor generates the key (`QRandomGenerator::system()`), writes the CSV first
  (backup `FILE.bak`, write `FILE.tmp`, fsync, atomic rename, preserving unknown columns and row order), and only then
  sends the command; the old key stays in a `previous_secret_key` column until the device answers with the new key,
  then it is removed. If the CSV cannot be written, the command is not sent.
- The CSV is plaintext secrets; the UI and docs say so and recommend storing it on an encrypted disk.

## Consequences

- No new dependency, no keychain prompts; files from the Manager app and from factory provisioning work as they are.
- A crash between CSV write and device acknowledgement leaves both keys in the file, so access is never lost.
