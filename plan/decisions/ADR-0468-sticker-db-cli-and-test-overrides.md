# ADR-0468 — CLI `hwio sticker db …` and `hwio sticker batch change …`; no key-file option outside test builds

- **Status:** Proposed
- **Date:** 2026-12-04
- **Decided by:** Matej Strnad (2026-12-04, answers to plan [0068](../features/0068-sticker-batch-changes-and-device-database.md)); Accepted when the plan is approved; D7, D18, D20, D24. Amends ADR-0346.

## Decision

- New commands: `hwio sticker db list|show|add|rename|tag|delete|import|export` and `hwio sticker batch change
  KEY=VALUE… [--from FILE] [--template NAME] [--count N] [--report FILE]`; `batch scan` stays for reading.
- `--keys FILE`, `$HWIO_STICKER_KEYS` and `hwio mcp --sticker-keys` are removed; every command uses the database.
- No command prints a key; `--json` never contains one. A key is given only from a file or stdin
  (`--secret-key-file F|-`), never as an argument (proposed, D24).
- **Test builds only** (`HWIO_TEST_OVERRIDES`, ADR-0127): `$HWIO_STICKER_TEST_KEYS=FILE` (a key CSV as the key
  provider) and `$HWIO_STICKER_TEST_DB=DIR` (database folder) with a fake keychain, so no test touches the user's
  keychain or database. Hardware-in-the-loop runs import a CSV into a test database.

## Consequences

- Scripts that used `--keys` must import once (`hwio sticker db import`).
- The CLI on a machine without a keychain works with a database created there (ADR-0464 fallback).
