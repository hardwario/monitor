# ADR-0511 — One device database for STICKER and CHESTER; a CHESTER is saved when the user says so

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (interview and decisions of 2026-12-11, plan
  [0075](../features/0075-saved-chesters-device-database.md) D1, D3–D8, D14, D16, D18). Amends ADR-0463 (the database
  is not STICKER-only), ADR-0466 (CHESTER connections recorded), ADR-0467 (CHESTER CSV) and ADR-0468 (CLI).

## Context

The user asked (2026-12-11) for "saving connected CHESTERs to bluetooth into database, as STICKERs". Plan 0068 (2.1,
unreleased) built a STICKER-only SQLite database and a "Saved STICKERs" page.

## Options considered

- Database: one shared database and page (chosen, D1) vs. a separate CHESTER store.
- Schema: tables per device type (chosen, D5) vs. one generic `device(type, serial)` table.
- Saving: automatically on every connect / **ask on the first connect** (chosen, D6) / only on an explicit Save.
- Names: rename before 2.1 (chosen, D7, since 0068 and 0075 ship together) vs. keep `stickerdb`.

## Decision

- One database and one **Saved devices** page for STICKER and CHESTER (type filter, shared tags, search, change log,
  CSV). Renamed before 2.1: `<AppData>/devices/devices.sqlite`, `libs/devicedb`, error ids `devicedb.*`, test override
  `$HWIO_DEVICE_TEST_DB`.
- CHESTER tables `chester`, `chester_tag`, `chester_log`, `chester_never`; 0068's STICKER tables unchanged.
- Saved per CHESTER (D3, D4): serial, name, product, hardware variant / revision, firmware name / version, Bluetooth
  address, first / last seen, last transport (Bluetooth or J-Link), change log. Kept until deleted (D18).
- **Saving is asked** (D6): after the first `info show` of an unknown CHESTER the device tab shows a non-modal banner
  [Save] [Not now] [Never for this device]; "Never" keeps only the serial in a do-not-save list. A Settings switch
  "Ask to save CHESTERs" turns the question off. The CLI saves only with `--save` (or `hwio chester db add`); a batch
  run of plan 0076 has one option "Save every CHESTER of this run". A saved CHESTER is updated on every connect.
- Recording happens only where `info show` already runs (GUI and CLI consoles, MCP console tools in a GUI tab); no extra
  shell queries (D16).
- Separate CHESTER CSV file (Manager's STICKER format unchanged); "All" exports two files (D8). CLI `hwio chester db …`
  (D14).

## Consequences

- Nothing about a CHESTER is stored until the user agrees; an unsaved CHESTER leaves no trace.
- 0068 and 0075 must ship together in 2.1, or the rename and schema are reconsidered.
