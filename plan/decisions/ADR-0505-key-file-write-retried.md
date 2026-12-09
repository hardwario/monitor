# ADR-0505 — The STICKER key file write is retried briefly

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (plan 0073, 2.1.0-alpha.1)
- **Related:** ADR-0342, plan 0041 (key file), plan 0073 R5c

## Context

The key file (`--keys FILE`, the CLI's `KeyStore`) is written atomically with `QSaveFile`: a temporary file is
renamed over the old one. Windows refuses that rename while another program holds the file open without delete
sharing (antivirus scanning it, a backup tool, an editor or a spreadsheet reading it). The CI found it in a test
that read the file while it was replaced. The write fails safely (`sticker.keys_write_failed`, nothing sent to the
STICKER), but the user has to try again.

## Decision

`KeyStore::rewrite` retries the atomic write up to 4 more times, 250 ms apart (at most 1 s more), then reports the
failure as before. On every platform (a genuine failure, such as a read-only folder, is reported 1 s later). Only
the key file; templates and other files are unchanged.

## Consequences

- A short lock by another program no longer fails a key change on Windows.
- The calling thread (CLI main thread, the GUI's database host thread) waits at most 1 s more on a failing write.
