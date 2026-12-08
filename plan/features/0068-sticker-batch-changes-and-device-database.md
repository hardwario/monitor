# 0068 — STICKER: batch changes and the database of saved STICKERs

- **Status:** In progress (phases A and B implemented 2026-12-04, phases C, D and E 2026-12-07; approved 2026-12-04, Matej
  Strnad: "Approve, start building"; D1–D20 as answered, D21–D25 as recommended)
- **Milestone:** release **2.1** (with plans 0041–0043 and 0058)
- **Author:** Claude, for Matej Strnad, 2026-12-04
- **Related ADRs:** ADR-0463 … ADR-0468 (Accepted 2026-12-04), ADR-0469 (Accepted 2026-12-07). Superseded or amended by them: ADR-0344 (key CSV — superseded),
  ADR-0004 (Qt modules of the backend — amended), ADR-0346 (CLI `hwio sticker` — amended), ADR-0347 (MCP read-only —
  amended), ADR-0350 (Manager-compatible files — kept), ADR-0457 (tools are pages — kept). Also ADR-0022, ADR-0024,
  ADR-0027, ADR-0031, ADR-0127 (test overrides), ADR-0342 (OpenSSL), ADR-0359 (user modes), ADR-0386 / ADR-0387.
- **Depends on:** plans 0041, 0042, 0043 as on branch `strnad/sticker-support-c12656`.

## Context

The user asked (2026-12-04): *"also do batch processing. When I have connected many stickers, I can update settings of
multiple of it. I will select what to change, and then scan stickers in batch. Connected stickers should be stored
into a database and imported/exported via CSV (you can look into Manager app)."*

What exists (branch `strnad/sticker-support-c12656`):
- The only key store is a **key CSV** the user picks in Settings (`KeyStore`, ADR-0344): `serial,name,secret_key,
  vendor_key,tags,previous_secret_key`. Monitor only reads it and writes a new key back after a key change. There is no
  add, rename, tag, delete, import or export. The CLI takes `--keys FILE` / `$HWIO_STICKER_KEYS`, MCP `--sticker-keys`.
- **Scan many** (plan 0043) reads STICKERs one after another, lists them for the session (≤ 1000) and can apply a whole
  template to each. It cannot write chosen settings, and an open error such as legacy firmware stops the scan.
- The Configuration form writes only changed fields, but always starts from a device read.

HARDWARIO Manager (`~/src/manager`, read 2026-12-04):
- **Batch write** (`sticker_config_nfc_controller.dart:84-102, 385-455`): a blank form; only the fields the user edits
  are staged; each tap writes exactly those with `save = true`; the loop continues on failure; no read before the write.
- **Saved STICKERs** (`domain/inventory/managed_sticker.dart`, `data/sticker_inventory.dart`): record `{serial, name,
  tags}`; secret key, vendor token and claim token in the phone's secure store per serial; a change log per serial
  (config diffs without secrets, retention Off / 30 / 60 / 90 days). Devices are added by claim, import, manual entry or
  a key change — not by scanning.
- **CSV** (`domain/inventory/sticker_inventory_csv.dart`): header `serial,name,secret_key[,vendor_key][,tags]`, RFC 4180,
  tags separated by `;`; import ignores unknown columns, first row of a serial wins, a malformed key imports the row
  without a key; merge keeps an existing name / key when the file's is empty and unions tags.

## Goals / Non-goals

**Goals**
1. **Batch change:** the user fills a blank configuration form (only filled settings are changed), then places
   STICKERs one after another; each is read, compared and written only where it differs (ADR-0465).
2. **A database of saved STICKERs** in SQLite (Qt SQL): serial, name, tags, keys, firmware, first / last seen, last
   batch result, change log (ADR-0463, ADR-0466). Every STICKER read is saved.
3. **Keys protected:** secret and vendor keys are stored encrypted with one master key kept in the OS keychain
   (QtKeychain); where no keychain exists, in a key file readable only by the user (ADR-0464).
4. **Saved STICKERs page** (global, like STICKER templates): list, search, add, rename, tags, delete, change log,
   **CSV import and export** in the Manager's format (ADR-0467).
5. **CLI** `hwio sticker db …` and `hwio sticker batch change …`; release builds have no key-file option (ADR-0468).
6. The key CSV of ADR-0344 becomes an import / export format only; an existing key file is imported once.
7. Texts in en, cs, de, pl, sk; docs in five languages.

**Non-goals**
- ATELOS claim / vault, QR import, tag colours, sharing the database between computers or users (export / import is the
  way), sync with the Manager app.
- Writing 1-Wire sensor addresses or slot types in a batch (per device; D8).
- Any database or key access over MCP or remote support beyond the key lookup the existing read-only tools need.
- Flashing in a batch (plan 0058 is one device at a time).

## User experience

### Batch tool (STICKER tab → Tools → **Batch**; replaces "Scan many")

Two modes on one page:
- **Read** — as today: every STICKER placed is read and listed; "Export all" (JSON / CSV, never keys).
- **Change** — step 1 **What to change**: the Configuration form in a new *blank* mode (sections LoRaWAN, Measurement &
  reporting, Sensors, History, Alarms; no Keys section, no 1-Wire). Nothing is selected at first; a setting the user
  fills in gets a tick and can be unticked. **Fill from template…** and **Fill from file…** tick everything the source
  contains. Alarms: one tick "Replace all alarms with these N", with the plan-0042 alarm wizard to edit them. A summary
  line: "3 settings will be changed on every STICKER." Validation as on the Configuration page; nothing invalid can start.
  Step 2 **Scan**: "Place the first STICKER on the reader." Each STICKER gets a row:

  | Row state | Text |
  |---|---|
  | reading | "Reading…" |
  | unchanged | "Already has these settings." |
  | written | "Changed N settings. The STICKER restarts." |
  | failed | the `hwio::Error` message and "what to do" (no key, wrong key, firmware 1.4, unsupported configuration version, rejected value) |

  Counters "Changed 12 · Already set 3 · Failed 1", a clear visual and (optional, Settings) sound signal per result so the
  user need not look at the screen. A STICKER placed again is read again and shows "Already has these settings."
  **Stop** ends the run; **Export report…** writes a CSV (serial, name, result, changed settings, error id, time).
  The run continues over a tab switch (ADR-0457). At most 1000 rows per run.
- The old option "apply template to each" is gone (D15); a template is applied through **Fill from template…**.

### Saved STICKERs (global page, rail entry next to "STICKER templates")

- Table: name, serial, tags, firmware, last seen, key state ("Key saved" / "No key" / "Key change not finished").
  Search by name / serial / tag; sort by column. Bounded to 100 000 rows (virtualised list).
- **Add…** (serial, name, secret key, optional vendor key — inline fields; keys are write-only: never shown again,
  only replaceable), **Rename**, **Tags**, **Delete…** (D16: confirmation "Delete 3 saved STICKERs? Their keys are
  deleted too; without a key a STICKER cannot be configured over NFC. Export them first if you may need them."),
  **Change log** of the selected STICKER.
- **Import…** → review view: "42 new, 7 updated, 2 skipped (line 9: invalid serial …)"; rows whose secret key differs
  from the saved one are listed with a choice for the whole import: **Use the file's keys** / **Keep the saved keys**
  (D13). A replaced key is kept as the previous key.
- **Export…** → view with the choice **With keys** ("The file contains the secret keys in plain text. Keep it
  safe.") / **Without keys**, a tick "Vendor keys" (off) and "Tags" (on); selection or all (D11). File name
  `saved-stickers-<date>.csv`.
- A STICKER tab's Info page links to its row; the unknown-device view gets **Add its key…**.

### Settings → STICKER

- The key-file row is replaced by: "Saved STICKERs: 128 (117 with a key)", **Open**, where the keys are protected
  ("System keychain" / "Key file in Monitor's data folder — less protected"), "Last export with keys: 2026-11-30 —
  5 keys were added or changed since" with **Export…** (D12), change-log retention (Off / 30 / 60 / 90 days, default 90),
  batch result sound (on / off).
- First start after the update with a key file configured: a one-time notice "Your STICKER key file was imported into
  Monitor's database (N STICKERs). The file was not changed." (import as D13 "use the file's keys" into an empty
  database).

### Errors (new stable ids, texts in five languages)

| Code | Message | Cause | What to do |
|---|---|---|---|
| `stickerdb.unavailable` | The database of saved STICKERs cannot be opened. | File damaged, locked or not writable (detail). | Run checks (Doctor). Restore from your last export. |
| `stickerdb.key_unavailable` | The saved STICKER keys cannot be unlocked. | The database was protected with the system keychain, which is not reachable here (or its entry is gone). | Start Monitor in your desktop session; or import your exported keys again. |
| `stickerdb.import_invalid` | The file could not be imported. | Line N: reason. | Fix the file; the format is serial,name,secret_key,vendor_key,tags. |
| `stickerdb.busy` | The database of saved STICKERs is busy. | Another HARDWARIO Monitor process holds it longer than 5 s. | Try again. |

`sticker.unknown_device` suggestion becomes "Add the key of this STICKER in Saved STICKERs, or import it."
`sticker.keys_file_invalid` / `sticker.keys_write_failed` stay as stable ids for the import / export paths and the
key-change path ("The new key could not be saved, so nothing was sent to the STICKER.").

## CLI

ADR-0468. `hwio sticker` (ADR-0346) loses `--keys FILE` and `$HWIO_STICKER_KEYS`; every command uses the database.

```
hwio sticker db list [--tag T] [--json]            # never prints keys
hwio sticker db show SERIAL [--log] [--json]       # facts, key state, change log
hwio sticker db add SERIAL [--name N] [--tag T]... [--secret-key-file F] [--vendor-key-file F] [--yes]
hwio sticker db rename SERIAL NAME | tag SERIAL [+T|-T]... | delete SERIAL... [--yes]
hwio sticker db import FILE [--keys file|keep] [--yes]     # prints the review; asks unless --yes
hwio sticker db export FILE [--with-keys] [--vendor-keys] [--no-tags] [--tag T] [--force]
hwio sticker config get [--with-keys] …            # LoRaWAN keys hidden unless --with-keys or --out FILE (ADR-0470)
hwio sticker batch change KEY=VALUE... [--from FILE] [--template NAME] [--count N] [--report FILE] [--yes]
hwio sticker batch scan …                           # unchanged (read)
```

Keys are never taken from the command line (they would land in the shell history): `--secret-key-file` reads a
file or `-` (stdin). `batch change` prints one line per STICKER and ends on Ctrl+C or `--count`; exit code = the
category of the worst failure. `hwio mcp` loses `--sticker-keys`. Test builds only (`HWIO_TEST_OVERRIDES`):
`$HWIO_STICKER_TEST_KEYS=FILE` and `$HWIO_STICKER_TEST_DB=DIR` (D18).

## Design

### Modules

```
libs/stickerdb   QtCore, QtSql (SQLite driver). StickerDatabase (one owned thread, bounded command queue),
                 schema + migrations, KeyVault (master key, encrypt / decrypt), IKeychain + QtKeychain adapter +
                 fallback key file, CSV import / export (reuses libs/sticker formats/csv), change log.
libs/sticker     IKeyProvider (find keys by serial; stage / commit / rollback of a new secret) — KeyStore (CSV) stays
                 as the import / export codec and the test-override provider.
libs/device      StickerSession takes an IKeyProvider; batch engine `StickerBatchChange` (compare + write).
app/gui          saved_stickers_view_model (+ list model), import / export views, batch view model (Read / Change),
                 Settings section; app/cli: db_commands, batch change; libs/mcp_tools: lookup + recordRead only.
```

Dependency direction: `stickerdb` → `sticker`, `crypto`, `core`; `device` → `sticker` (the interface only); apps wire
`stickerdb` into `device`. `libs/sticker` and `libs/device` never include Qt SQL.

### Database (ADR-0463)

- File `<AppData>/stickers/stickers.sqlite` (per user; the portable copy of plan 0065 uses the same per-user folder,
  ADR-0445), created with user-only permissions (0600 / owner-only ACL), WAL mode, `busy_timeout` 5 s, foreign keys on.
- Tables: `meta(key, value)` (schema version, database id, key source, key check value, last export with keys,
  keys changed since); `sticker(serial PK, name, firmware, config_version, first_seen, last_seen, last_result,
  last_result_at, secret_key, previous_secret_key, vendor_key)` (the three key columns are ciphertext blobs);
  `tag(serial, tag)`; `log(id, serial, at, kind, base, changes_json, fw, config_version)`.
- **One owned thread** (`std::jthread`) owns the `QSqlDatabase` connection and the keychain calls; requests travel
  through a bounded queue (64; full → `internal.queue_full`), results as values through our own queue to the caller
  (the pattern of `StickerSession` after the TSan fix of 2026-12-02). No Qt SQL object crosses threads.
- GUI, CLI and `hwio mcp` may have the file open at once: every write is one transaction; readers retry within the busy
  timeout; `stickerdb.busy` after it.
- Migrations are forward-only by schema version; a newer schema than the binary knows → `stickerdb.unavailable`
  ("Update HARDWARIO Monitor").
- Bounds: 100 000 STICKERs, 32 tags per STICKER (32 characters each, Manager's normalisation), change log ≤ 200 entries
  per STICKER and the retention setting, `changes_json` ≤ 16 KiB, import file ≤ 16 MiB.

### Keys (ADR-0464)

- `KeyVault`: a random 32-byte **master key**; each stored key is `nonce(12) ‖ AES-256-GCM(key bytes) ‖ tag(16)` with
  AAD = database id ‖ serial ‖ column name, so a ciphertext cannot be moved to another row, column or database (D21).
  AES-GCM through the runtime-loaded OpenSSL 3 of `libs/crypto` (new `aesGcmSeal` / `aesGcmOpen`, same loader).
- Master key source, recorded in `meta.key_source` together with a check value (the encryption of a fixed block):
  1. **keychain** — QtKeychain entry service `com.hardwario.monitor`, key `sticker-db/<database id>`;
  2. **file** — `<AppData>/stickers/master.key`, user-only permissions, used only when a database is *created* where no
     keychain is available (D5); Settings and Doctor say "less protected".
- A database is never given a second master key: if `key_source` is keychain and the entry cannot be read (SSH
  session, CLI on a server, deleted entry) or the check value does not match → `stickerdb.key_unavailable`; plain
  functions (basic info, listing without keys, import of rows without keys) still work. Moving from the file to the
  keychain is an explicit action in Settings ("Protect with the system keychain") that re-encrypts in one transaction.
- QtKeychain is asynchronous and needs an event loop: the database thread runs a `QEventLoop` for the duration of a
  keychain job (as the BLE host thread, ADR-0141), with a 30 s timeout (a system prompt may be showing).
- Decrypted keys exist only as `crypto::SecretKey` (zeroised) on the way to `StickerSession`; never in QML, models,
  logs, `--json`, MCP replies or the diagnostics report. The diagnostics report excludes `<AppData>/stickers/`.
- **Key changes** keep ADR-0344's rule: the new secret is committed to the database (`previous_secret_key` = old)
  *before* the command is sent; `commit` clears the previous key when the device answers with the new one; `rollback`
  restores it when the device refused. Crash-between-stage-and-commit test as today.

### Batch change (ADR-0465)

- `ConfigForm` blank mode in `sticker_config_view_model`: no read values; a row is *selected* when it has a value; the
  frame meter shows frames per STICKER. Shared by the batch tool and (later) nothing else.
- `StickerBatchChange` (libs/device, no GUI): for each opened STICKER — `get_config` (paged) → compare the selected
  settings → nothing differs: `Unchanged`; else `set_param` of the differing fields only, `save` on the last frame
  (`alarms_replace` when alarms are selected and differ) → `Written` on the Ack. It does **not** wait for the restart
  (D14): the session is closed with MB_EN cleared and the tool waits for the next tag (no field recovery, so no lift
  prompt on ask-user readers). A lost reply after a restarting write is `sticker.outcome_unknown` → row "Not confirmed —
  place it again to check".
- Open failures become **rows**, never stop the run (fixes `onOpenFailed` of plan 0043): `sticker.unknown_device`,
  `sticker.rejected` (wrong key), `sticker.legacy_firmware`, `sticker.firmware_not_answering`,
  `sticker.unsupported_config_version`, `sticker.no_power`; only reader-level errors (`nfc.no_reader`,
  `dependency.pcsc_not_found`, reader failed) stop it.
- Every result is recorded in the database (`last_result`, change log entry with the changed settings).
- The reader hold and the automatic re-read rules of the 2026-12-02 merge apply unchanged.

### Recording reads (ADR-0466)

- `recordRead(serial, basicInfo, config?)` after every successful bootstrap in GUI, CLI and MCP tools: creates the row
  if missing (without a key), updates firmware / config version / last seen, and appends a change-log entry when the
  configuration differs from the last logged one (diff of non-secret settings; the four LoRaWAN key fields and the
  claim / vendor tokens are never logged).
- MCP (amends ADR-0347): the `sticker_*` tools look keys up and call `recordRead`; there is no tool or resource that
  lists, reads or changes the database, and no reply contains anything from it except the name already shown today.
- A database that cannot be opened never blocks a read that needs no key; with keys needed the tool reports the
  database error.

### Import / export (ADR-0467)

Codec = the existing `KeyStore::parse` rules (a superset of the Manager's import) and a writer for the Manager's
export headers. Import is two steps (`plan` → review → `apply` in one transaction). Export with keys updates
`meta.last_export_with_keys` and clears the "changed since" counter only when every row with a key was exported.
`previous_secret_key` is exported only with keys and only for rows with an unfinished key change.

### Packaging and build

- Qt: `Qt6::Sql` + the `sqldrivers/qsqlite` plugin in the deploy allow-list of all three installers; `Qt6::DBus`
  (Linux, through QtKeychain). ADR-0004's list of backend Qt modules gains QtSql and QtDBus (ADR-0463).
- QtKeychain 0.18.0 through CPM, pinned tag + hash, static, `BUILD_TESTING=OFF`, `BUILD_TRANSLATIONS=OFF`,
  `BUILD_TEST_APPLICATION=OFF`; its install rules excluded (`EXCLUDE_FROM_ALL`); licence (BSD 3-clause) in the
  third-party notices. Linux: build needs `libsecret-1-dev`; deb `Depends: libsecret-1-0` (added by dpkg-shlibdeps);
  the AppImage bundles its own libsecret (decision "Bundle it", 2026-12-07). macOS: no extra entitlement (decision 2026-12-07 "Leave it out, test on a Mac": a signed, not sandboxed app is
  expected to reach the login keychain without `keychain-access-groups`; to be checked once on a Mac with the signed
  app - if it fails, the keys fall back to the key file and the question is reopened). Windows: Credential Manager.
- Doctor: `sticker-database` (opens, schema, writable), `sticker-key-protection` (keychain / file, reachable).

## Decisions requiring user confirmation

| # | Question | Decision (by user, 2026-12-04) | ADR |
|---|---|---|---|
| D1 | Where the database lives | SQLite holding the keys; CSV only for import / export | ADR-0463 |
| D2 | SQLite library | Qt SQL module | ADR-0463 |
| D3 | Key protection | OS keychain | ADR-0464 |
| D4 | Keychain layout | one master key; keys encrypted in the database | ADR-0464 |
| D5 | No keychain available | fall back to a key file readable only by the user | ADR-0464 |
| D6 | Keychain code | QtKeychain; Qt D-Bus, libsecret and the macOS entitlement accepted | ADR-0464 |
| D7 | Existing key CSV, `--keys`, `$HWIO_STICKER_KEYS`, `--sticker-keys` | database only; CSV is an import / export format | ADR-0463, ADR-0468 |
| D8 | Alarms and 1-Wire in a batch | alarms yes (replace the table), 1-Wire no | ADR-0465 |
| D9 | What to change | blank form, only edited fields; fill from template / file | ADR-0465 |
| D10 | Read before write | read, write only differences, skip unchanged | ADR-0465 |
| D11 | Keys in the export | chosen at each export; vendor keys a separate tick | ADR-0467 |
| D12 | Guard against losing the keys | reminder to export (Settings, Doctor); no automatic key copies | ADR-0467 |
| D13 | Import: key differs from the saved one | asked in the review, per import; replaced key kept as previous | ADR-0467 |
| D14 | After a batch write | move on after the STICKER's answer; no wait for the restart | ADR-0465 |
| D15 | "Apply template to each" | replaced by the Change mode with "Fill from template" | ADR-0465 |
| D16 | Deleting saved STICKERs with keys | confirmation that names the loss | ADR-0467 |
| D17 | Who records reads | GUI, CLI and MCP (MCP never lists or changes the database) | ADR-0466 |
| D18 | Keys in tests | test builds only: key-CSV override, fake keychain, temporary database | ADR-0468 |
| D19 | Per-device data | firmware, first / last seen, last result, change log with retention; batch report CSV | ADR-0466 |
| D20 | CLI names | `hwio sticker db …`, `hwio sticker batch change …` | ADR-0468 |
| D21 | Encryption of the stored keys | AES-256-GCM, random nonce per value, bound to database id, serial and column | ADR-0464 |
| D22 | Migration of a configured key file | imported once at the first start, file untouched, notice shown | ADR-0463 |
| D23 | A failed row in a batch, an unknown STICKER | an unknown STICKER is still saved (without a key) so it can be found and given a key | ADR-0466 |
| D24 | Key entry on the command line | only from a file or stdin, never as an argument | ADR-0468 |
| D25 | Order of delivery | phase A (batch change on today's key CSV) first, then the database; both in 2.1 | — |
| D26 | DevEUI, JoinEUI, DevAddr in a batch (2026-12-07) | not selectable: they belong to one STICKER | ADR-0469 |
| D27 | LoRaWAN keys in a batch and on the command line (2026-12-07) | `batch change` refuses them; `config set` takes them only from `--from FILE` | ADR-0469 |
| D28 | Batch result sound (2026-12-07) | Qt Multimedia in the GUI; two short sounds; setting default off | ADR-0469 |

## Implementation steps

Phase A — batch change (no database needed; verified alone)
- [x] A1 `IKeyProvider` seam in `libs/sticker`; `KeyStore` implements it; `StickerSession`, CLI, MCP tools and GUI use
      the interface (no behaviour change; all existing tests pass).
- [x] A2 `StickerBatchChange` in `libs/device` (compare, write differences, alarms replace, results, no restart wait);
      open failures as results; tests on the fake ST25DV (unchanged, written, each failure kind, lost reply, placed again).
- [x] A3 Blank mode of the config form; batch view model with Read / Change modes; `BatchTool.qml`; report CSV; removal
      of "apply template to each"; ViewModel and Qt Quick tests.
- [x] A4 CLI `hwio sticker batch change`; end-to-end tests on the fake scenarios.

Phase B — database backend
- [x] B1 `libs/crypto`: `aesGcmSeal` / `aesGcmOpen` with NIST vectors, tamper and wrong-AAD tests.
- [x] B2 `libs/stickerdb`: schema, migrations, owned thread + queue, CRUD, tags, change log with bounds and retention;
      tests incl. two processes on one file, busy timeout, damaged file, newer schema.
- [x] B3 `IKeychain`, fake keychain (tests), QtKeychain adapter (CPM), fallback key file, `KeyVault`; key-source and
      check-value rules; tests: keychain unavailable for an existing database, no second key, move file → keychain.
- [x] B4 `IKeyProvider` on the database incl. stage / commit / rollback and the crash test; `recordRead`.
- [x] B5 Import (plan / review / apply) and export; port of the Manager's 22 CSV tests against the database.

Phase C — switch-over
- [x] C1 GUI, CLI and MCP use the database; `--keys`, `$HWIO_STICKER_KEYS`, `--sticker-keys`, `sticker/keysFile`
      removed; test-only overrides (D18); one-time import of a configured key file (D22).
- [x] C2 `recordRead` in GUI, CLI and MCP paths; batch results recorded; diagnostics report excludes the folder.
- [x] C3 All existing tests moved to the overrides; HIL test and plan 0041 step 17 notes updated.

Phase D — GUI
- [x] D1 Saved STICKERs global page (table, search, add, rename, tags, delete, change log).
- [x] D2 Import review view, export view; Settings → STICKER section; export reminder; unknown-device "Add its key…".
- [x] D3 Qt Quick and ViewModel tests (no key ever in a model or QML property; 960 × 600 in Czech).

- [x] D4 ADR-0469: the seven per-device settings (DevEUI, JoinEUI, DevAddr, four LoRaWAN keys) refused by
      `StickerBatchChange`, absent from the blank form, left out (and named) by Fill from template / file; the batch
      result sound through Qt Multimedia (`app/gui` only; two WAV files through Git LFS); tests.

Phase E — CLI, checks, packaging, docs
- [x] E1 `hwio sticker db …`; end-to-end tests (`--json` never contains a key). ADR-0469 in the CLI: `batch change`
      refuses the seven per-device settings as KEY=VALUE and leaves them out of `--from` / `--template`; `config set`
      takes LoRaWAN keys only from `--from FILE`.
- [x] E2 Doctor checks; error texts; translations cs / de / pl / sk (0 unfinished); glossary.
- [x] E3 Packaging: Qt SQL + SQLite plugin, Qt Multimedia (ADR-0469), QtKeychain, deb dependencies, macOS entitlement, third-party notices; CI Qt
      modules and `libsecret-1-dev`. **Open:** the macOS entitlement (not added) and the Qt Multimedia plugins (not
      shipped) are deviations to confirm, see the implementation notes of E2–E4.
- [x] E5 ADR-0470: `hwio sticker config get` hides the four LoRaWAN keys unless `--with-keys` or `--out FILE`;
      end-to-end tests; docs.
- [x] E4 Docs in five languages (`sticker-nfc.md`: Batch, Saved STICKERs, import / export, key protection, backup;
      `cli.md`, `mcp.md`, `troubleshooting.md`, `CLAUDE.md` Commands).

## Tests and verification

- Unit, CLI end-to-end, MCP and Qt Quick tests as listed per step; **no test ever uses the real keychain or the
  user's database** (fake `IKeychain`, temporary database; a test asserts the real paths are not opened).
- Security checks as tests: no key bytes in any log, `--json`, MCP reply, QML property, report CSV, change log or
  diagnostics zip; export without keys contains none; ciphertext moved between rows fails to open.
- `linux-debug`, ASan + UBSan, TSan (the database thread and the keychain wait), clang-tidy zero findings,
  clang-format, qmllint, `check_translations`, `tools/check-lfs.sh`, `tools/check-includes.sh`.
- Cannot be verified on this machine — CI or manual: Windows (Credential Manager, the SQLite plugin in the MSI and
  the portable ZIP), macOS (keychain with the signed app, entitlement), Linux without a keyring (fallback file),
  an AppImage on a system without libsecret.
- Manual with hardware (user): batch change of 3 STICKERs incl. one already set and one without a key; key change
  with the database; import of a Manager export and export back into the Manager.

## Implementation notes (2026-12-04, phase A)

Built in worktree `strnad/sticker-support-c12656` (commits "Plan 0068 A1" … "A3: translations"); phase B runs in
another worktree.

- **A1** `sticker::IKeyProvider` (`libs/sticker/include/hwio/sticker/key_provider.h`, with `DeviceKeys`):
  `std::optional<DeviceKeys> find(std::uint32_t serial)` (**not const**: the GUI's key file reloads when it changed on
  disk; `KeyStore` keeps its const `find` as well), `Status stageNewSecret(serial, const crypto::SecretKey&)`,
  `Status commitNewSecret(serial)`, `Status rollbackNewSecret(serial)`. Not thread-safe; calls are never concurrent
  (owner thread, or the worker while the owner blocks - the CLI key change). `KeyStore` and the GUI's
  `StickerKeyFile` implement it; the CLI (`StickerContext::keys`), MCP tools, the tab's key lookup and the key-change
  wizard use it. `StickerSession::applyKeys(IKeyProvider&)` hands a provider's keys to the client (used by the batch
  engine); the three existing hand-over paths are unchanged (they differ slightly; no behaviour change).
- **A2** `libs/device/…/sticker_batch_change.h`: `StickerBatchSelection` (settings + an explicit `replaceAlarms` with
  the rule table), `batchSelectable` (on wire, NFC-writable, not `sensorN_rom` / `sensorN_type`, not a rule),
  `validateBatchSelection`, `batchSelectionFrom` (template / file → selection + the left-out names),
  `batchDifferences` (rules compared decoded; the whole selected table is sent with `alarms_replace`),
  `changeSticker` (worker; `setWaitForRestart(false)`), `classifyBatchOpenError` (Wait / Device / Reader),
  `StickerBatchChange` (owner-thread key lookup, `change()`, `failed()`, `record()`), the recorder hook
  `IStickerBatchRecorder` (null in phase A), `buildBatchReportCsv`. Fake ST25DV: `dropRepliesOf(command, n)` for
  the lost-reply test. `cap_w1_sensors` counts as selectable (only addresses and slot types are refused).
- **A3** `StickerConfigViewModel(parent, BatchForm)`: blank form (no Keys section, no 1-Wire rows), `SelectedRole`
  and `setSelected` (untick; tick sets a switch / choice to its shown value, numbers are ticked by typing),
  `replaceAlarms`, `fillFrom`, `batchSelection`, `setLocked`. New per-tab wizard id `sticker-batch-alarm`
  (`WizardId::StickerBatchAlarm`, the alarm wizard on the batch form). `StickerBatchViewModel` has modes Read /
  Change; after every Change result the engine session is cancelled (MB_EN cleared) and the next STICKER is read
  once the NfcService snapshot showed the reader without a tag (also after a device-level open failure in both
  modes). `StickerTabViewModel::Hooks::keysRefused` reports a refused key (`sticker.rejected`) as a failed row.
  Starting while the tab's STICKER is not on the reader only takes its session to free the reader. The tool is
  renamed "Batch". Counters count `notConfirmed` under Failed; rows and counters follow the latest result of a
  serial (a written STICKER placed again becomes "Already has these settings."); the report has one row per row.
- **A4** `hwio sticker batch change KEY=VALUE… [--from FILE] [--template NAME [--dir DIR]] [--count N]
  [--report FILE] [--yes]`: `--dir` added (the template folder, as `template apply`, so tests never touch the
  user's folder); `--from` needs a file with exactly one configuration; template, then file, then KEY=VALUE (wins);
  a 1-Wire KEY=VALUE is a usage error, a template's / file's 1-Wire settings are left out with a note. Exit code =
  the failure with the highest exit code (not-confirmed counts as a failure); the summary is the final `--json`
  envelope after one event per STICKER. `--count` counts every STICKER with a result (also failed ones).
- **Deviations / open:** no sound - Monitor has neither QtWidgets nor QtMultimedia, so there is no system beep; the
  setting `sticker/batchSound` and the hook `StickerBatchViewModel::soundRequested` exist, but no Settings switch is
  shown (a switch that makes no sound would mislead; user decision). Texts avoid plurals: "Settings changed: N. The
  STICKER restarts." and "Settings to change on every STICKER: N" instead of "Changed N settings" / "N settings will
  be changed". The LoRaWAN section of the batch form includes `radio_deveui` (per-device identity) as the plan's
  section list says - worth a decision whether it should be selectable in a batch. CLI KEY=VALUE accepts the LoRaWAN
  keys (the GUI form has no Keys section).
- **Verification (2026-12-07, phase A, after the clang-tidy clean-up):** `linux-debug` build without warnings in our
  code (the one warning is `-Wcharacter-conversion` in the third-party `.cpm-cache/replxx` source) and `ctest -LE hil`
  2652/2652 passed; `linux-tidy` zero findings; `linux-tsan` `ctest -LE hil` 2569/2569 passed, no ThreadSanitizer
  report; `all_qmllint` clean; `check_translations` 0 unfinished in cs, de, pl, sk and catalogs up to date;
  `translation_lint` OK; clang-format-21, `tools/check-includes.sh`, `tools/check-lfs.sh` pass. Not verified:
  hardware (manual batch of 3 STICKERs), Windows / macOS builds.

## Risks and open points

1. **The database holds the only copy of the keys.** A lost keychain entry (new OS user profile, reinstall of the
   system) makes them unreadable; only the export reminder guards against it (D12).
2. **Keychain differences per OS** (prompts, locked keychain, headless sessions) cannot be tested here; the fallback
   file is weaker protection and must be shown as such.
3. Removing `--keys` changes every STICKER CLI example, the docs of plan 0041 and the HIL procedure.
4. Two new backend Qt modules and one third-party library enlarge the installers and the update obligations.
5. A batch that moves on after the Ack does not prove the STICKER restarted with the new settings; the report says
   "written", and placing it again verifies.
6. Concurrent GUI + CLI + MCP writers on one SQLite file: WAL and short transactions; `stickerdb.busy` is possible.
7. MCP `recordRead` writes non-secret rows on behalf of an AI client; it never returns database content.

## Implementation notes (2026-12-04, phase B)

Implementation agent, branch `strnad/impl-0068-stickerdb` (from `f6510adf`). Steps B1, B2, B3 and B5 are done; B4
(the `IKeyProvider` adapter and wiring `recordRead`) is not: only its database side exists (see "Key API").

- **B1** `libs/crypto`: `aes_gcm.h` (`aesGcmSeal` / `aesGcmOpen`, `gcmRandomNonce`), `aes256_key.h` (`Aes256Key`,
  zeroised like `SecretKey`). `EVP_aes_256_gcm` and `EVP_DecryptFinal_ex` added to the own declarations; the RAII
  context moved to `src/cipher_context.h`. Vectors: GCM test cases 13–16 (AES-256, 96-bit IV), cross-checked with
  Python `cryptography` 46.
- **Errors** `stickerdb.unavailable` (io), `stickerdb.busy` (timeout), `stickerdb.import_invalid` (io),
  `stickerdb.key_unavailable` (dependency) with the plan's texts, rc.4 baseline rows (io.read_failed, timeout,
  io.read_failed, dependency.jlink_not_found), English troubleshooting anchors only. Categories are a mechanical
  choice (exit codes 3, 9, 3, 4).
- **B2** `libs/stickerdb` (`hwio_stickerdb`, QtCore + QtSql): `StickerDatabase` with one owned `std::jthread` that
  creates, uses and destroys the `Worker` (the only owner of the `QSqlDatabase` connection and the master key);
  `BoundedQueue` of 64 jobs (Reject → `internal.queue_full`); results as `std::future<Result<T>>`; requests still
  queued at close get `cancelled` (never a broken promise). Every write is `BEGIN IMMEDIATE`; `busy_timeout`,
  `journal_mode=WAL`, `synchronous=FULL`, `foreign_keys`, `secure_delete`. The file is created 0600 (folder 0700)
  before SQLite opens it. Schema v1 as the plan; `meta` keys `schema_version`, `database_id`, `key_source`,
  `key_check`, `last_export_with_keys`, `keys_changed_since`.
  Change log: `base` = 1 for a full snapshot, `changes_json` = a flat JSON object `"group.setting": "value"`
  (`settingKey` / `formatSettingValue`), the Manager's base + diff folding and re-baselining on pruning; secret and
  off-wire settings are filtered twice. Retention **Off = no age limit** (as the Manager's 0); 200 entries always.
  An entry over 16 KiB is not stored (warning).
- **B3** `IKeychain` (`keychain.h`), `FakeKeychain` + `FakeKeychainStore` (`hwio_stickerdb_fake`, built only with
  tests or `HWIO_TEST_OVERRIDES`), `QtKeychainAdapter` (`hwio_stickerdb_keychain`, `system_keychain.h`). Master key
  per database, `nonce ‖ GCM ‖ tag`, AAD `"HWSK" ‖ 1 ‖ u16 len ‖ database id ‖ u32 serial ‖ u16 len ‖ column`
  (big-endian). The check value encrypts "hwio-stickerdb-1" at serial 0, column `key_check`. The master key is set
  up in `open()` inside the write lock while `meta.key_source` is absent: keychain (written, read back, compared);
  the key file only when there is no `IKeychain` or it reports `NoBackend` (QtKeychain `NoBackendAvailable` /
  `NotImplemented`); any other keychain failure leaves the key source absent (keys locked, retried by
  `unlockKeys()`). An existing `master.key` is reused, never replaced. The master key is read lazily on the first
  key operation; a failure is remembered until `unlockKeys()`. `protectWithKeychain()` writes a new master key to the
  keychain, re-encrypts every stored key in one transaction, then deletes `master.key`.
- **Key API (for B4 / C)**: `findKeys(serial)` → `optional<sticker::DeviceKeys>` (the `KeyStore::find` shape),
  `setKeys`, `stageNewSecret` / `commitNewSecret` / `rollbackNewSecret` with the `KeyStore` semantics and errors
  (`sticker.unknown_device`, `usage.invalid_argument` when staged, a failed write → `sticker.keys_write_failed`;
  `stickerdb.busy` / `stickerdb.key_unavailable` as they are). A crash test runs a child process that stages and
  `_Exit`s.
- **B5** `planImport(text)` → `shared_ptr<const ImportPlan>` (counts, rows with lines, issues, conflicts) →
  `applyImport(plan, UseFileKeys | KeepSavedKeys)` in one transaction (re-checked against the rows as they are
  then). Parsing is `KeyStore::parse` + `find`; the file order and lines come from `formats::decodeCsv`. Export
  writes the Manager headers through `QSaveFile` with owner-only permissions.
- **QtKeychain** 0.18.0, `https://github.com/frankosterfeld/qtkeychain/archive/refs/tags/0.18.0.tar.gz`, SHA-256
  `837af59f2b950760a73eff81ccae817f7d3051183b447438dc610bb984a41691` (tag commit `e86bc3cb`). Static, no tests,
  translations or test application, `EXCLUDE_FROM_ALL`, AUTOMOC off around it, hardening flags, no clang-tidy,
  `-Wno-ignored-attributes` on Linux (libsecret.cpp). On Linux it needs `libsecret-1-dev` (pkg-config, REQUIRED)
  and Qt DBus; it lists `secret-1;gio-2.0;gobject-2.0;glib-2.0` as private link libraries although `libsecret.cpp`
  also loads `secret-1` through `QLibrary`.
- **Packaging / CI**: licence row and `QtKeychain-BSD-3-Clause.txt`; `sqldrivers/libqsqlite.so` in the Linux
  allow-list; macOS and Windows keep only the SQLite driver after macdeployqt / windeployqt (not verifiable here, and
  nothing links Qt SQL into the apps before phase C). `libsecret-1-dev` in ci.yml (lint, linux, fuzz), the release
  gate's install line and the Linux build Containerfile. The deb `Depends: libsecret-1-0` and the macOS entitlement
  are left for E3.

Decisions taken as the conservative reading (to confirm): a whole file that cannot be imported is
`stickerdb.import_invalid` (cause = KeyStore's line and reason); an export without keys keeps the Manager header
with empty `secret_key` cells; vendor keys follow the same per-import choice as secret keys; a row with an
unfinished key change never gets its keys replaced by an import (listed as an issue); the file's
`previous_secret_key` is imported only for new rows; "last export with keys" is set and the counter cleared only
when every saved secret key (and every vendor key, if any) was exported; a planned import of a file with keys
while the keys are locked is `stickerdb.key_unavailable`, a keyless file imports.

Open points: QtKeychain's job queue (`JobExecutor`) belongs to the thread of the first job, so the adapter refuses
calls from any other thread: phase C must keep one `StickerDatabase` (one database thread) per process for its
lifetime. After a 30 s keychain timeout the job object is destroyed while QtKeychain may still hold the request.
`PRAGMA journal_mode = WAL` on a new file opened by two connections at once returned SQLITE_BUSY without the busy
handler (seen once in the TSan run); it is retried within the busy timeout. `open()` takes the write lock only while
no master key is set up; change logs are pruned on append and by `setRetention()` (the retention is a per-process
option, so the apps must pass the user's setting). An import counts the rows once (100 000 rows: about 4.5 s in the
debug build).

Verification (2026-12-04, Linux, clang 21, system Qt 6.10.2): `linux-debug` build without warnings; `ctest -LE hil`
all passed except `I18n.ErrorTextsDifferFromEnglishInCzech`, `I18n.EveryLanguageTranslatesErrorTexts` and
`DocsAnchors.EveryErrorIdHasAnAnchorInEveryLanguage` (the new error ids have no cs / de / pl / sk texts and anchors yet;
`check_translations` is stale for the new strings too). `linux-tidy`: zero findings on hwio_core, hwio_crypto,
hwio_remote, hwio_stickerdb, hwio_stickerdb_fake, hwio_stickerdb_keychain and the stickerdb / crypto test targets
(and their dependencies). `linux-asan` and `linux-tsan`: the 87 tests of hwio_stickerdb_tests and hwio_crypto_tests
passed. clang-format-21, `tools/check-includes.sh`, `tools/check-lfs.sh --untracked` clean. Not verified: Windows,
macOS, the real OS keychain (no program here ever constructs the adapter), the installers.

## Implementation notes (2026-12-07, phase C)

Implementation agent, branch `strnad/sticker-support-c12656` after the merge of phase B (`4f52fb01`). The merge built
without changes; its baseline `ctest -LE hil` had only the three known failures of phase B (untranslated
`stickerdb.*` texts and anchors), fixed here.

- **B4** `stickerdb::DatabaseKeyProvider` (`database_key_provider.h`): `IKeyProvider` over `StickerDatabase`, blocking
  (CLI, workers, the host thread only). `IKeyProvider::find()` has no error channel, so a failed lookup returns
  nullopt there and keeps the error in `lastError()`; `lookup()` returns `Result<optional<DeviceKeys>>` - every
  key-needing path uses it, so a locked or busy database is its `stickerdb.*` error, never `sticker.unknown_device`
  (test). `StickerDatabaseHost` (`sticker_database_host.h`): the one database of a process - an owned `std::jthread`
  with a bounded queue (64, Reject) that opens the database lazily on the first request that needs it (the open
  blocks, a new database may wait for a keychain prompt), answers on futures, remembers a failed open for its
  lifetime (no second database thread, no second master key), `findKeys` / `stage` / `commit` / `rollback` /
  `recordRead` / `recordResult` / `importKeyFileOnce` (D22) / `run<T>()`, and - test builds only - a key CSV as the
  key provider (`setTestKeyFile`). `HostKeyProvider`: the host as a blocking `IKeyProvider` (CLI). `takeResult()`
  turns a dropped request into `cancelled`. `appDatabaseOptions()` (new target `hwio_stickerdb_app`, linked only by
  the `hwio` and `hwio-monitor` executables, never by `hwio_cli_impl`, `hwio_gui` or a test): `<AppData>/stickers`
  with `createSystemKeychain()` (an adapter error is the open error - never a key-file database instead); test
  builds: `$HWIO_STICKER_TEST_DB=DIR` (a `FakeKeychain` that reports no keychain: `DIR/master.key`, so the processes
  of one test share it), `$HWIO_STICKER_TEST_KEYS=FILE`; with neither variable and QStandardPaths' test mode on,
  no database at all. `IStickerBatchRecorder::recordBatchResult(result, selection)` (the selection added) and
  `batchResultRecord()`: result id (`unchanged`, `written`, `not_confirmed` or the error id) and, for `written`,
  the selected settings (the alarm table included) as the written values; nothing for a result without a serial.
  Tests: 11 `KeyProviderTest` cases (stage / commit / rollback through the adapter, locked keys, the crash between
  stage and commit through the provider in a child process, lazy open, remembered failure, test key file, D22
  imported / not empty / unreadable, closing), `ResultRecordsCarryTheIdAndTheWrittenSettings`.
- **C1 CLI** `StickerStore` (owned by `main()`, `Context::stickers`): the host is created by the first STICKER
  command; then D22 (the GUI's former `sticker/keysFile` read from the shared settings file, imported into an empty
  database, one stderr line, the setting removed - kept when the database cannot be opened) and, if
  `$HWIO_STICKER_KEYS` is set, one stderr line that it is no longer read. Records are posted without waiting and
  waited for before the process ends (a failure is logged, never the command's error). `--keys` and `--sticker-keys`
  are gone (usage error, exit 2). `KeyNeed::Owner` / `Vendor` return the database error; `Any` goes on without keys.
  `hwio sticker db import FILE [--keys file|keep] [--yes]`: review (new / updated / unchanged / skipped, lines not
  used, the serials whose key differs), confirmation (`--yes`), apply; never prints a key.
- **C1 GUI** `StickerDatabaseService` replaces `StickerKeyFile` (`AppViewModel::stickers`,
  `AppOptions::stickerDatabase`, null in tests of other parts and in the self-test): owns the host (shared with the
  MCP access) and polls the futures with a timer (15 ms while any is pending, at most 256), callbacks on the GUI
  thread guarded by a QPointer context - the GUI thread never waits for the database. The STICKER tab looks the
  keys up asynchronously ("Reading STICKER…" until then; a newer lookup replaces an older one); a database error is
  the tab's error with the keyless view (basic info, claim info still work); `keysChanged` (an import) looks
  unknown STICKERs up again. The key change wizard stages in the database, keeps the tab busy from the stage on and
  sends the command only after the stage succeeded; commit / rollback asynchronously; the vendor token is looked up
  asynchronously before Next. Batch: hook `noKeys` (no key, or the database error) makes the row; the recorder
  forwards results; Read mode records the configuration it read. Settings → STICKER: "Saved STICKERs: N (with a
  key: M)", where the keys are protected, the D22 notice with Dismiss (also shown as a toast). Unknown-device view:
  "No key of STICKER N is saved", how to import (`hwio sticker db import FILE`), Read again; no file chooser.
- **C2** `recordRead` after every successful bootstrap: GUI `onOpened` and the tab coming back (recheck), CLI
  `openSticker` and every `batch change` STICKER, `batch scan` / GUI Read mode with the configuration, MCP
  `sticker_*` tools. MCP: `ToolsOptions::stickers` (`StickerKeyAccess`: `findKeys` future + `recordRead`, nothing
  else); the tools poll the lookup. Test `NoToolResourceOrReplyExposesTheDatabase` (tools, resources, templates,
  prompts and every STICKER tool's reply: no database words, no key hex / base64, no name, tag or record field).
  Diagnostics: `libs/diag` leaves out every file of a `stickers` folder, `stickers.sqlite*` and `master.key`
  whatever a caller lists (test).
- **C3** `CliProcess::environment()` sets `HWIO_STICKER_TEST_DB` for every `hwio` child (and removes
  `HWIO_STICKER_KEYS` / `HWIO_STICKER_TEST_KEYS`): a child does not run in test mode, so this is what keeps it away
  from the user's folder and keychain. GUI tests: `GuiTest::stickerDatabase()` / tst_gui: a temporary database with
  the fake keychain; `StickerDatabaseService::setTestKeyFile()` replaces `StickerKeyFile::setFile()`; in-process
  tests run in test mode, so `appDatabaseOptions()` and `createSystemKeychain()` refuse anyway. The keychain adapter
  is in no test binary (only the executables link `hwio_stickerdb_app`). New e2e tests: `--keys` / `--sticker-keys`
  rejected, `$HWIO_STICKER_KEYS` notice, import + use + conflicts, set-key through the database, D22 once / not into
  a used database, D23 keyless row; GUI: read recorded, D22 notice, no key in a service property. HIL: see plan 0041
  step 17 note. Docs: `CLAUDE.md` Commands, `docs/en/cli.md`, `docs/en/mcp.md`, `tests/nfc_scenarios/README.md`.
- **Phase A leftovers:** "The list is full (limit: %1)…", "The report was written to %1. STICKERs in it: %2.",
  Read mode "Start reading"; glossary rows (Batch, Read / Change, report, saved STICKERs, system keychain; "Scan
  many" removed). Translations cs / de / pl / sk of all new texts and of the phase B `hwio::stickerdb` texts;
  `stickerdb.*` anchors in every language (de / pl / sk keep the English error blocks of their files).
- **Mechanical choices:** retention is the default (90 days) everywhere - there is no setting yet (phase D); a
  failed open of the database is not retried in a process; the D22 notice texts avoid plurals ("STICKERs imported:
  N"); the GUI opens the database also for the Settings → STICKER status (its first STICKER use when no STICKER was
  read yet); `db import` refuses (usage error) an import with differing keys without `--keys`.

## Implementation notes (2026-12-07, phase D)

Implementation agent, branch `strnad/sticker-support-c12656` after phase C.

- **D1** Global page "Saved STICKERs" (`sticker-saved`, icon `device`, order 96: the rail row right after "STICKER
  templates"; `qml/sticker/tools/SavedStickersPage.qml`). `SavedStickersViewModel` + `SavedStickerListModel`
  (`viewmodels/sticker/saved_stickers_view_model.h`): roles serial, name, tags, firmware, last seen, key state
  (text and id `saved` / `none` / `unfinished`), selected, current - no key role. Loaded only when the page asks
  (`refresh()` when it is shown), so the database is not opened because the page exists. Search in the database
  (debounced 200 ms), sort in the view model (column header click, toggles the direction), bounded by the
  database's `list` limit (100 000 rows); a ListView (virtualised). A database change (`databaseChanged`) reloads
  the shown list (500 ms debounce); newer requests replace older ones (generation counters). Actions: Add… (inline
  view; serial, name, tags, secret key, vendor key - the key fields `PasswordEchoOnEdit`, cleared right after a
  save, never read back), Rename, Tags, Delete… (D16 title with `%n`, D16 text), Change log of the current row.
  Add semantics: a secret key is required; for an existing row the name (if given) renames it and the tags are
  appended; replacing a saved key asks first (ConfirmDialog, then the old key becomes the previous key); a row
  with an unfinished key change is refused (finish or cancel it in its tab first).
- **D2** Import… → a review view of the page (file, counts, line reasons - at most 200 lines shown, then "More
  lines: N" -, the serials whose key differs, one choice for the whole import, "Keep the saved keys" preselected),
  the file is read and planned on the database thread (`StickerDatabaseHost::planImportFile`). Export… → a view
  of the page: Without keys (default) / With keys with the plain-text warning, Vendor keys unticked and Tags
  ticked by default, all or the selection, file name `saved-stickers-<yyyy-MM-dd>.csv`. Settings → STICKER: the
  count line with Open, where the keys are protected and "Protect with the system keychain" (only while the
  master key is in a key file), the last export with keys and the keys changed since
  (D12) with Export… - it opens the export view with keys and vendor keys ticked and no selection, the only
  export that counts as a complete backup -, change-log retention Off / 30 / 60 / 90 days (setting
  `sticker/logRetentionDays`, default 90; `setRetention` at once, and `appDatabaseOptions(retention)` at the
  start - the CLI (E1) should read the same key), batch result sound on / off (`sticker/batchSound`, default off - the setting of phase A).
  STICKER tab Info page: "Show in Saved STICKERs" opens the page at its row. Unknown-device view: "Add its key…"
  (opens the Add view with the serial filled in), the CLI wording removed; `sticker.unknown_device` suggestion
  "Add the key of this STICKER in Saved STICKERs, or import it." (the cause text and `docs/*/troubleshooting.md`
  are left for E2 / E4).
- **D3** `saved_stickers_test.cpp` (8 GoogleTest cases, among them `NoKeyInAnyRolePropertyOrLogLine`: every role,
  every property of the view model, the model and the service, every log line and the export without keys contain
  no key hex / base64), `tst_saved_stickers.qml` (rail row, Add clears its key fields and keeps no key in the page,
  search / sort / delete, import and export views, Settings section, layout at 960 × 600 in Czech),
  `tst_sticker.qml` (Info page link, unknown-device Add its key…), `sticker_tools_test.cpp` (blank batch form
  without the seven settings, Fill from template note, batch sound through a fake player).
- **D4** Helper `hwio::sticker::isPerDeviceSetting(const Setting&)` (`hwio/sticker/config_schema.h`): the secret
  settings plus `radio_deveui`, `lrw_joineui`, `lrw_devaddr`. `StickerBatchChange`: `batchSelectable` excludes
  them, `validateBatchSelection` refuses them (`invalid_argument`, "%s belongs to one STICKER and cannot be
  changed in a batch"), `BatchSelectionFromConfig::perDevice` names the ones a template / file had (a subset of
  `dropped`); the GUI's Fill from template / file says "Not taken over, they belong to one STICKER: …". Result
  sound: `IResultSound` / `SilentResultSound` (`app/gui/src/sound/result_sound.h`), `QtResultSound`
  (`result_sound_qt.cpp`, two `QSoundEffect`s, compiled only when `find_package(Qt6 Multimedia)` succeeds;
  `-DHWIO_REQUIRE_SOUND=ON` makes a missing module a configure error - for the release builds and CI), WAV files
  `app/gui/assets/sounds/batch-done.wav` / `batch-failed.wav` (generated tones, 22 050 Hz 16-bit mono, Git LFS).
  `written` / `unchanged` play "done", anything else "failed".
- **Phase C leftovers:** the test key file (`setTestKeyFile`, `$HWIO_STICKER_TEST_KEYS`) is compiled only with
  `HWIO_STICKERDB_TEST_KEYS` (PUBLIC define of `hwio_stickerdb` when tests or test overrides are built), so a
  release package without tests has no such path; new test binary `hwio_stickerdb_app_tests` asserts that
  `createSystemKeychain()` and `appDatabaseOptions()` refuse in test mode (no real folder, no keychain).
- **Not verified here:** `result_sound_qt.cpp` (Qt Multimedia is not installed on the development machine; the
  silent build is what was built and tested). E3 must add Qt Multimedia to CI and the installers.


## Implementation notes (2026-12-07, step E1)

Implementation agent, branch `strnad/impl-0068-cli-db` (from `1acc08d8`); `app/cli` and its tests only.

- `app/cli/src/sticker_db_commands.*`: `list [--tag T]`, `show SERIAL [--log]`, `add`, `rename`, `tag`, `delete`,
  `import` (unchanged), `export`; every command calls `StickerDatabase` through `StickerDatabaseHost::run`. `--json`:
  rows as `{serial, name, tags, keyState ("saved" / "none" / "change_not_finished"), vendorKey, firmware,
  configVersion, firstSeen, lastSeen, lastResult, lastResultAt}` (ISO 8601 UTC), `show --log` adds `log` (`changes` as
  the stored JSON object). A serial that is not saved is `sticker.unknown_device` with own English texts ("Not a saved
  STICKER: N.", exit 2).
- Choices to confirm: `add` of a saved serial (e.g. a keyless D23 row) fills in the name, adds tags and sets the keys
  (replacing a saved key asks: `add --yes`, an option the plan did not list; a secret key over an unfinished key change
  is refused); a failed key write after a new row takes the row back. Key files: 32 hex digits, white space around
  them ignored, at most 256 bytes, never quoted; both keys from stdin refused. `tag` takes `+T` / `-T` as extra
  arguments of the command (CLI11 would read `-T` as an option): the command has no help flag of its own (`-h` /
  `--help` alone print its help) and global options go before `sticker`. `delete` refuses the whole command when a
  serial is not saved. `export` refuses an existing file (`io.file_exists`) unless `--force` (an option the plan did
  not list; as `uicr read`; the STICKER `config get --out` / `batch --report` overwrite), never a symbolic link;
  `--vendor-keys` needs `--with-keys`; `--tag T` without a match is a usage error and writes nothing; the plain-text
  warning goes to stderr in every output mode.
- ADR-0469 in the CLI (`sticker_commands.cpp`, `isPerDeviceSetting` marked "replace by the shared helper after the
  merge"): `batch change` KEY=VALUE naming DevEUI, JoinEUI, DevAddr or a LoRaWAN key is a usage error (checked on the
  name before any value is parsed); from `--from` / `--template` they are left out with one stderr line "Not taken
  over, they belong to one STICKER: …" (every output mode); `config set` refuses a LoRaWAN key as KEY=VALUE naming
  `--from FILE`, a file still sets it.
- Tests: `app/cli/tests/sticker_db_e2e_test.cpp` (14), every output and log file of each run checked for the keys
  (lower / upper hex, base64, first half). Docs: `docs/en/cli.md` rows of the db commands, `config set`, `batch change`.

## Implementation notes (2026-12-07, steps E2–E4)

Implementation agent, branch `strnad/sticker-support-c12656`, after the E1 merge.

- **E1 merge leftovers:** the CLI uses the shared `sticker::isPerDeviceSetting` and the engine's `perDevice` list
  ("Not taken over, they belong to one STICKER: …" on stderr; "Left out" lists only the other dropped settings). The
  CLI reads the change-log retention from the same setting as the GUI (`sticker/logRetentionDays`, default 90 days;
  `retentionFromDays` and `exportReminderDue` in `stickerdb/types.h`, shared by GUI and CLI).
- **E2 Doctor checks** (`libs/diag`, 13 checks now): `sticker-database` (10 s) and `sticker-key-protection` (15 s,
  depends on `sticker-database`), in the GUI Doctor and `hwio doctor`, on the process's one `StickerDatabaseHost`
  (`EnvironmentContext::stickers`; `StickerDatabaseHost::Options::directory`).
  - The Doctor never creates the database: a missing file is Ok "Not created yet (no STICKER saved)". The CLI doctor
    uses the host without the one-time key-file import or its notices (`StickerStore::sharedHost()`).
  - Writable = `BEGIN IMMEDIATE` + a no-op `UPDATE meta`, rolled back (`StickerDatabase::checkWritable()`).
  - Every STICKER problem is a **Warning**, never Failed (STICKER support is optional, as the NFC checks); a database
    that cannot be used makes the key check Skipped.
  - "less protected" (key file) and the export reminder (D12) are part of the Ok text, not a warning or a new error
    id. The key check unlocks the keys if needed, which may show the system's keychain prompt.
  - No serial, name, tag or key in any result (tested). Tests: `libs/diag/tests/sticker_checks_test.cpp` (8, temporary
    database + fake keychain), `DiagCli.DoctorChecksTheSavedStickersWithoutCreatingThem`.
  - Error texts that still said "key file": `sticker.unknown_device` (cause), `sticker.rejected` (suggestion),
    `sticker.keys_write_failed` (message, cause, suggestion), `crypto.auth_failed` (suggestion). Ids unchanged.
    Translations cs / de / pl / sk, 0 unfinished; glossary: key protection / less protected, backup, Run checks.
- **E3 packaging:**
  - Qt SQL and the qsqlite plugin were already in the deploy lists (phase C); Qt D-Bus is linked on Linux.
  - libsecret ("Bundle it"): not listed in the deb `Depends` by hand — dpkg-shlibdeps adds `libsecret-1-0` (a second,
    explicit relation would be a duplicate); `check-packages.sh` asserts it is in `Depends` and that the AppImage
    carries `usr/lib/libsecret-1.so.0`; licence notice for the AppImage copy (LGPL-2.1). glib stays the system's.
  - QtKeychain BSD notice: `licenses.cmake`, deb `copyright`, About › Licenses (11 rows).
  - Qt Multimedia (ADR-0469): `qtmultimedia` in every CI / release Qt install and the Linux Containerfile;
    `HWIO_REQUIRE_SOUND=ON` in the `*-package` presets and the CI / release configure lines (the local `linux-debug`
    still builds without the module). CI pulls every LFS object (`git lfs pull`), `*.wav` is already an LFS pattern.
  - **Deviation — Qt Multimedia plugins not shipped.** The plan says the library and its plugins; only the libraries
    are shipped, **no multimedia backend plugin and no FFmpeg** (size, FFmpeg licence notices), because
    `QSoundEffect` falls back to its own audio output without a backend plugin. **Unverified:** Qt Multimedia is not
    installed on the development machine and CI pins Qt 6.8; to confirm with the user and on each OS. The deploy step removes `multimedia/` plugins and FFmpeg
    libraries after macdeployqt / windeployqt (`--skip-plugin-types … multimedia`). `libpulse0` in the Linux CI and
    Containerfile; the deb gets it through shlibdeps.
  - **Deviation — macOS `keychain-access-groups` entitlement not added.** It is a restricted entitlement that needs a
    team-ID-prefixed value and a provisioning profile; CI signs ad hoc and ADR-0126 / `sign-and-notarize.sh` allow
    only `disable-library-validation`. Expected (**unverified**, the plan above says it falls back to the file-based
    keychain): QtKeychain uses the login keychain without it. To be decided with the user.
  - Windows: nothing extra. No installer manifest or size test exists; the MSI and ZIP come from the installed tree.
- **E4 docs:** `sticker-nfc.md` and `troubleshooting.md` in all five languages (new anchors `saved-stickers`,
  `key-protection`, `import-export`, `backup`; `key-file` kept); `cli.md` and `mcp.md` are English only by design
  (docs/README.md). `CLAUDE.md` Commands lines checked, already correct.
- **Not verified on this machine:** Windows (Credential Manager, qsqlite in MSI / ZIP, windeployqt without the
  multimedia plugins), macOS (keychain in the signed app, FFmpeg removal, sound without a backend plugin), the
  AppImage (bundled libsecret, sound through libpulse), the deb (shlibdeps relations, lintian), CI (the qtmultimedia
  install and the `HWIO_REQUIRE_SOUND=ON` configure).
- **Found by the final checks:** About › Licenses in a development build had no QtKeychain file
  (`install_paths.cpp` dev list; `tst_update` failed); clang-format and clang-tidy findings in the E1 files
  (`sticker_commands.cpp`, `sticker_db_commands.cpp`, `sticker_db_e2e_test.cpp`) and in the new Doctor tests, fixed.
  Polish "Run checks (Doctor)" is now „Uruchom sprawdzanie (Doctor)“ as the button (was „Uruchom testy“).

## Decisions confirmed during the implementation (2026-12-07, Matej Strnad)

- **libsecret (E3):** "Bundle it" - QtKeychain keeps its link-time dependency on libsecret; the deb package depends
  on `libsecret-1-0`, the AppImage carries its own copy. This replaces the sentence "AppImage uses the system library
  (QtKeychain loads it at run time)" in *Packaging and build*.
- **Fill from template / file in a batch:** "Leave out, name them" (ADR-0469).
- **`hwio sticker db import` with differing keys and no `--keys`:** "Refuse, name --keys" (as built in phase C).
- **Phase B details, "Accept all four":** an export without keys keeps the key columns, empty; a file with keys can
  be imported only while the saved keys are unlocked; an import never overwrites a key change that is not finished;
  retention Off means no age limit, the 200 entries per STICKER still apply.

## Decisions confirmed during the implementation (2026-12-07, second round, Matej Strnad)

- **macOS entitlement:** "Leave it out, test on a Mac" - see *Packaging and build*; a manual check on a Mac is owed.
- **Qt Multimedia backend plugins:** "Libraries only, test per OS" - no media backend plugin, no FFmpeg in the
  installers; the result sound is checked by hand on each OS, the plugins are added only if it is silent.
- **`db add --yes`, `db export --force`:** "Keep both" (now in the CLI section).
- **`hwio sticker config get` and the LoRaWAN keys:** "Hide unless asked" - ADR-0470, step E5.

## Implementation notes (2026-12-07, step E5)

Implementation agent, branch `strnad/sticker-support-c12656`.

- **One marker, in the backend** (`config_schema.h`): `sticker::hiddenKeyMarker` (`<redacted>`, the text MCP already
  used), `shownSettingValue(setting, value, withKeys)` (used by MCP `sticker_config` and the CLI) and
  `refuseHiddenKey(setting, text)`. The marker is refused as the value of a LoRaWAN key by `parseSettingValue`, the
  proto3 JSON reader and the config CSV reader (usage.invalid_argument, "… marks a hidden LoRaWAN key, it is not a
  key …"; the setting named, the value never quoted). New translatable string, cs / de / pl / sk translated.
- **`config get`**: keys as `<redacted>` on standard output and in `--json` (also the `--json` envelope of
  `--out FILE`); one stderr line "The LoRaWAN keys are hidden. Show them with --with-keys or write them to a file with
  --out FILE." in every output mode, only when a key was hidden and without `--out`. `--with-keys` shows them.
- **Deviation from "as today" — `--out FILE` did not contain the keys before.** The Manager export left them out
  (ADR-0350, `ConfigExportAndImportFiles` asserted it). As ADR-0470 decides, `config get --out` now writes them:
  `formats::ExportKeys::With` (new last parameter of `buildConfigExportJson` / `buildConfigExportCsv`, default
  `Without`; the GUI and `batch scan --out` stay without keys); the JSON as base64, the CSV as four extra upper-case
  hex columns (`lorawan.nwkkey`, `appkey`, `nwkskey`, `appskey`); both read back by `config set --from`. The file is
  written as before (QSaveFile, overwrites, normal permissions; as `lrw-keys --out`).
- **Not changed (other outputs that show keys, outside ADR-0470):** `hwio sticker param get lorawan.lrw_nwkkey` and
  `hwio sticker lrw-keys` still print the keys they are asked for; to decide whether they need the same rule.
- Tests: `StickerDbCli.ConfigGetHidesTheLoRaWANKeys`, `ConfigGetWithKeysShowsThem`,
  `ConfigGetOutWritesTheKeysToTheFileOnly`, `ConfigSetRefusesTheHiddenKeyMarker` (stdout, stderr and the log files
  checked for every spelling of the keys); `ConfigExportKeys.*` (2, `libs/sticker`); `FakeNfcCli.ConfigExportAndImportFiles`
  now expects the key in the `--out` file. Docs: `cli.md` row; `sticker-nfc.md` (five languages) key-care paragraph.
- Verification (2026-12-08): linux-debug build and ctest (2813 tests; `StdinLineReader.NotifyAfterEachPushAndBlockingWhenFull`
  failed once under machine load, unrelated to E5, passed on every rerun), linux-tidy zero findings (one
  `misc-include-cleaner` fix, `<cstddef>` in `sticker_db_e2e_test.cpp`), clang-format-21 clean, `check_translations`
  0 unfinished in cs / de / pl / sk.
