# ADR-0464 — STICKER keys are stored encrypted with one master key kept in the OS keychain (QtKeychain)

- **Status:** Proposed
- **Date:** 2026-12-04
- **Decided by:** Matej Strnad (2026-12-04, answers to plan [0068](../features/0068-sticker-batch-changes-and-device-database.md)); Accepted when the plan is approved; D3, D4, D5, D6, D21.

## Context

The database of ADR-0463 holds secret keys and vendor keys of up to 100 000 STICKERs. The user's rule: the STICKER
secret key never leaves the customer's machine. Until now the keys were plain text in a CSV.

## Options considered

- Protection: plain in a user-only file; **OS keychain (chosen)**.
- Layout: **one master key in the keychain, keys encrypted in the database (chosen)**; one keychain entry per STICKER.
- Code: **QtKeychain (chosen)**; own adapters per OS.
- No keychain available: refuse; **fall back to a user-only key file (chosen)**; passphrase.

## Decision

- A random 32-byte master key per database. Each stored key is `nonce(12) ‖ AES-256-GCM ‖ tag(16)` with the
  database id, serial and column name as associated data (proposed, D21), through the OpenSSL 3 of `libs/crypto`.
- The master key is kept in the OS keychain through **QtKeychain** (BSD 3-clause, CPM, pinned tag and hash): Windows
  Credential Manager, macOS Keychain (data-protection keychain with the app's entitlement), Linux Secret Service /
  KWallet (needs Qt D-Bus; libsecret loaded at run time).
- Only when a database is **created** where no keychain is available, the master key goes to
  `<AppData>/stickers/master.key` (user-only permissions); Settings and Doctor show "less protected".
- The database records its key source and a check value. It never gets a second master key: an unreachable keychain
  entry or a wrong check value is the error `stickerdb.key_unavailable`. Moving from the file to the keychain is an
  explicit action.
- Keychain access goes through an `IKeychain` interface; tests use a fake and never touch the real keychain.

## Consequences

- A copied database file is useless without the keychain entry; a lost keychain entry loses the keys (ADR-0467 reminder).
- New dependencies: QtKeychain, Qt D-Bus, libsecret (deb dependency, build-time headers), a macOS signing entitlement.
- CLI use over SSH or on a server works only with a database that was created there (fallback file).
- Windows and macOS behaviour is verified in CI and manually, not on the development machine.
