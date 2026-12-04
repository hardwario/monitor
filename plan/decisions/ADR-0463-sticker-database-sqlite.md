# ADR-0463 — Saved STICKERs live in a SQLite database (Qt SQL) that holds the keys; the key CSV is import / export only

- **Status:** Proposed
- **Date:** 2026-12-04
- **Decided by:** Matej Strnad (2026-12-04, answers to plan [0068](../features/0068-sticker-batch-changes-and-device-database.md)); Accepted when the plan is approved; D1, D2, D7, D22. Supersedes ADR-0344; amends ADR-0004 and ADR-0346.

## Context

ADR-0344 made a user-chosen key CSV the only store of STICKER keys, written back on a key change. The user wants the
STICKERs he connected stored in a database, managed in the app and imported / exported via CSV as in the HARDWARIO
Manager app (plan 0068).

## Options considered

1. A Monitor-managed file in the key-CSV format. 2. **A SQLite database holding everything including keys (chosen).**
3. Keys stay in the user's CSV, a separate database without keys. SQLite: **Qt SQL module (chosen)** or the SQLite
source through CPM.

## Decision

- One per-user database `<AppData>/stickers/stickers.sqlite` (user-only permissions, WAL) holds serial, name, tags,
  keys (encrypted, ADR-0464), facts and the change log (ADR-0466). It is the only key store of GUI, CLI and MCP.
- Access through `Qt6::Sql` with the SQLite driver, from one owned thread of the new `libs/stickerdb`; no Qt SQL
  object crosses a thread. ADR-0004's list of Qt modules the backend may use gains **QtSql** and (for ADR-0464)
  **QtDBus**; still never QtGui / QtQuick / QtWidgets.
- The key CSV format (`serial,name,secret_key,vendor_key,tags`) remains as the Manager-compatible import / export
  format (ADR-0350, ADR-0467). `--keys`, `$HWIO_STICKER_KEYS`, `hwio mcp --sticker-keys` and the setting
  `sticker/keysFile` are removed from release builds (ADR-0468).
- A key file configured before the update is imported once into the empty database at the first start; the file is
  not changed (proposed, D22).
- ADR-0344's ordering rule is kept: a new secret is durable in the store, with the old one as the previous key, before
  the command is sent to the STICKER.

## Consequences

- Add, rename, tag, delete, search, change log and results become possible; several processes share one store.
- The database is the only copy of the keys on this computer (export reminder, ADR-0467).
- The SQLite driver plugin must be deployed by all three installers; every STICKER CLI example and test changes.
