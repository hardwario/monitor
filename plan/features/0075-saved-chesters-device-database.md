# 0075 — Saved CHESTERs in the device database

- **Status:** Approved (2026-12-11, Matej Strnad: "Approve, release 2.1"; D1–D19 as answered on 2026-12-11)
- **Milestone:** release **2.1**, together with plan 0068 (user, 2026-12-11, D7)
- **Author:** Claude, for Matej Strnad, 2026-12-11 (interview of 2026-12-11)
- **Related ADRs:** builds on ADR-0463 … ADR-0468 (plan 0068, on branch `strnad/impl-0068-stickerdb`), ADR-0084 and
  ADR-0471 (Bluetooth pairing, passkey), ADR-0186 (device secrets kept out of files), ADR-0166 / ADR-0200 (`info show`
  on every connect), ADR-0347 (MCP read-only), ADR-0350 (Manager-compatible files), ADR-0457 (tools are pages),
  ADR-0027 (translations), ADR-0127 (test overrides). **New:** ADR-0511 (one device database, saved on ask), ADR-0512 (passkey stored encrypted),
  ADR-0513 (use and change log), Accepted 2026-12-11. **Amended by them:** ADR-0463 (one
  database for every device type), ADR-0464 (the master key also protects CHESTER passkeys), ADR-0466 (CHESTER
  connections recorded), ADR-0467 (CHESTER CSV), ADR-0468 (CLI), ADR-0084 and ADR-0471 ("the app never stores
  passkeys"), ADR-0186 (a passkey may be kept, encrypted, in the database).
- **Depends on:** plan 0068 (branch `strnad/impl-0068-stickerdb`): phase B (done there: `libs/stickerdb`, `KeyVault`,
  QtKeychain, import / export) and phases C–E (not done: `recordRead` wiring, the Saved STICKERs page, `hwio sticker
  db`). Used by plan 0076 (CHESTER batch config: connects over Bluetooth with the saved passkey) and plan 0077.

## Context

The user's idea (2026-12-11): *"saving connected CHESTERs to bluetooth into database, as STICKERs"*.

His answers in the interview (2026-12-11) are decisions D1–D4 below: one database and one **Saved devices** page for
STICKER and CHESTER; the Bluetooth passkey stored encrypted with plan 0068's master key, never shown again and never
over MCP; identity + last seen + a change log of configuration writes; CHESTERs connected over J-Link saved too.

What exists today (verified in code, branch `strnad/impl-0069-rc7`):
- **Identity.** On every Connected of a local console session (J-Link RTT and Bluetooth NUS alike, `BleSession` is a
  `ConsoleSession`, `libs/device/include/hwio/device/ble_session.h:92`) the GUI starts a `DeviceInfoWatcher`
  (`app/gui/src/viewmodels/device_tab_view_model.cpp:736-746`, not for remote sessions) that asks `info show` silently
  and parses it with `parseInfoShow` (`libs/device/include/hwio/device/device_info.h`). Real CHESTER output
  (`libs/device/tests/completion_test.cpp:92-105`): `vendor name`, `product name`, `hardware variant`, `hardware
  revision`, `firmware name`, `firmware version`, `serial number`, `claim token`, `ble devaddr`, **`ble passkey`**.
  The CLI asks it only in `hwio chester app console` (`app/cli/src/chester_commands.cpp:212-222`) and `hwio ble
  console` without `--console-file` (`app/cli/src/ble_commands.cpp:556-560`); `… command` and MCP tools do not ask.
- **Passkey.** CHESTER needs a bonded link with passkey entry (ADR-0084; default `123456`, `chester.cpp:283-287`).
  Once the computer holds a bond, reconnecting needs **no passkey at all**. A passkey is needed only for the first
  pairing on a computer, after a lost bond (reflash, ADR-0484) or on another computer.
  - Linux: the app's own BlueZ agent asks (`BlePasskeyRequested`, `ble_session.h:160-164`); the GUI shows a dialog
    prefilled with the default, the CLI prompts on a TTY or takes `--passkey N` (`ble_commands.cpp:372-450`). The
    value is a number 0…999999 (`libs/hw/ble/include/hwio/hw/ble/types.h:72-78`, `parsePasskey`).
  - Windows: `QBluetoothLocalDevice::requestPairing` (`libs/hw/ble/src/qt_ble_api.cpp:852`); the OS shows its own
    dialog. The app cannot supply the passkey there.
  - macOS: no pairing call (`qt_ble_api.cpp:806-808`, `ble.pairing_not_supported`); CoreBluetooth asks on the first
    encrypted access. The app cannot supply the passkey there either.
  - ADR-0084 and ADR-0471 say the passkey is **never stored**; `types.h:72-74` repeats it in code.
- **Secrets already readable from the device:** `info show` prints the passkey (console files redact it, ADR-0186
  amendment, `chester.cpp:163`); the MCP tool `read_pib` returns `ble_passkey` read from the device
  (`libs/mcp_tools/src/tools/target_tools.cpp:845`). Neither is changed by this plan (see D17).
- **Bluetooth id.** `BleDeviceId` is a string (`types.h:20`): the MAC address on Linux and Windows, a per-computer
  CoreBluetooth UUID on macOS (`qt_ble_api.cpp:230`). The device's own address is `ble devaddr` of `info show`.
- **Configuration.** There is no structured CHESTER configuration model: settings are shell commands
  (`<module> config <param> <value>`, `config save`) and `config show` prints them (`chester.cpp:166`, plan 0063).
- **Plan 0068's database** (`strnad/impl-0068-stickerdb`, `libs/stickerdb/src/worker.cpp:323-343`): file
  `<AppData>/stickers/stickers.sqlite`, schema v1 with tables `meta`, `sticker(serial INTEGER PK 1…2^32-1, …)`, `tag`,
  `log`; keys sealed with AES-256-GCM, AAD `"HWSK" ‖ 1 ‖ database id ‖ u32 serial ‖ column`. The schema is
  STICKER-shaped; CHESTER serials are a separate number space that can collide with STICKER serials.

## Goals / Non-goals

**Goals**
1. A CHESTER the user connects to (Bluetooth or J-Link) is saved in the device database of plan 0068 with its identity
   and first / last seen when the user says so: the GUI asks "Save this CHESTER?" on the first connect, the CLI saves
   with `--save`, a batch run of plan 0076 with one option per run (D1, D3, D4, D6). A saved CHESTER is updated on
   every later connect.
2. The Bluetooth passkey is saved encrypted; on Linux pairing answers the agent with it, so the user types nothing
   (D2, D11).
3. One **Saved devices** page for STICKER and CHESTER: type filter, the same tags, search, delete, change log and CSV
   import / export (D1).
4. A change log of configuration writes per CHESTER (D3), filled by plan 0076 and, per D13, by the console.
5. CLI for every function; MCP records connections but never lists the database or returns a passkey.
6. Texts in en, cs, de, pl, sk; docs in five languages.

**Non-goals**
- Batch configuration (plan 0076), the same command on many CHESTERs (plan 0077).
- Supplying the passkey to the Windows or macOS pairing dialog (D11 decides whether anything is done there).
- Storing claim tokens, LTE / LoRaWAN credentials or any other CHESTER secret.
- Other device types (nRF generic, Wimber); the design must not block them (D5).
- Sharing the database between computers other than by CSV; sync with the Manager app.

## User experience

### Saved devices page (replaces 0068's "Saved STICKERs", D1)

- Rail entry **Saved devices**. Filter chips **All · STICKER · CHESTER**; search by name / serial / tag / Bluetooth
  address; tags as in 0068 (32 per device, 32 characters, Manager normalisation).
- Table with *All*: type, name, serial, tags, firmware, last seen, secret state. With *CHESTER*: name, serial, hardware
  variant, firmware + version, Bluetooth address, last seen, last connection ("Bluetooth" / "J-Link"), passkey state
  (**Passkey saved** / **No passkey** / **Passkey did not work** — see D12).
- CHESTER actions: **Rename**, **Tags**, **Set passkey…** (write-only field, digits 0–999999: "The passkey is used only
  to pair this computer with the CHESTER. It is not shown again."), **Forget passkey**, **Delete…**, **Change log**,
  and (D15) **Connect via Bluetooth**.
- Delete with a saved passkey: "Delete 3 saved CHESTERs? Their saved passkeys are deleted too." (no warning of loss:
  the passkey can be read from the device again over J-Link).
- Import / Export as in 0068, with the format chosen per D8 / D9.

### Connecting

**Save this CHESTER? (D6, decided 2026-12-11)** After the first `info show` answer of a CHESTER that is neither saved
nor on the do-not-save list, the device tab shows a non-modal banner (it never blocks the console):

> Save this CHESTER (2159018247) to Saved devices? Its Bluetooth passkey is saved encrypted. [Save] [Not now] [Never for this device]

- **Save** creates the row with everything `info show` gave (passkey per D10) and records this connection.
- **Not now** stores nothing; the banner comes back at the next connect.
- **Never for this device** stores only the serial number in a do-not-save list (no name, address or passkey);
  **Saved devices › Do-not-save list** shows it and can remove it.
- Settings switch **Ask to save CHESTERs** (default on). Off = no banner and nothing new is saved; already saved
  CHESTERs are still updated.
- An unsaved CHESTER leaves nothing in the database, and a passkey typed while pairing it is not saved (D10).
- Plan 0076's batch page has one option **Save every CHESTER of this run** (default on) instead of a banner per device.

- No change to connecting itself. After the first `info show` answer the device bar shows the saved name when one
  exists ("Kitchen CHESTER · 2159018247"); the Bluetooth scan list shows the saved name next to the address (D15).
- Linux, pairing needed and a passkey saved for that Bluetooth address: the agent is answered at once; the status line
  says "Pairing with the saved passkey…". If pairing fails with it, the passkey is marked "did not work" and the next
  attempt (the **Pair** action of `ble.pairing_failed`) shows the passkey dialog as today (D12).
- Linux, the user typed a passkey in the dialog and pairing succeeded: it is saved when that CHESTER is saved (D6, D10).

### Settings → Saved devices (0068's STICKER section, extended)

"Saved devices: 128 STICKERs (117 with a key), 14 CHESTERs (9 with a passkey)", **Open**, key protection (shared),
change-log retention (shared), and two switches (D6 / D10): **Ask to save CHESTERs** (on), **Save Bluetooth
passkeys** (on).

### Errors

No new error id is expected: database failures are 0068's errors, renamed `devicedb.*` (D7); a failed save of a
connection is logged at warning level and never interrupts the console. A wrong saved passkey surfaces as today's
`ble.pairing_failed` with the extra cause "The saved passkey was not accepted." and suggestion "Pair again and enter
the passkey; Monitor saves the new one."

## CLI

Decided in D14 (mirrors 0068's `hwio sticker db`, ADR-0468):

```
hwio chester db list [--tag T] [--json]          # never prints a passkey; passkey state only
hwio chester db add [--jlink|-a ID]              # connect, read info show, save (no console)
hwio chester db never SERIAL | never --remove SERIAL   # the do-not-save list
hwio chester db show SERIAL [--log] [--json]
hwio chester db rename SERIAL NAME | tag SERIAL [+T|-T]... | delete SERIAL... [--yes]
hwio chester db passkey set SERIAL --passkey-file F|-  |  passkey forget SERIAL
hwio chester db import FILE [--yes]   |   export FILE [--with-passkeys] [--tag T]
```

- A passkey is never an argument of `db passkey set` (shell history, D24 of 0068); `--passkey-file -` reads stdin.
  The existing `--passkey N` of `ble pair / console / command` (ADR-0471) stays and wins over a saved one.
- `hwio ble pair / console / command` on Linux answer the agent with the saved passkey when no `--passkey` is given,
  also without a TTY and with `--json` (today they cancel there, `ble_commands.cpp:390-427`).
- `hwio chester app console` and `hwio ble console` save a new CHESTER only with `--save` (D6); an already saved one is
  updated on every connect (their `ConsoleLearning` already asks `info show`). The CLI never prompts to save. `…
  command` records nothing (D16).
- Test builds only (`HWIO_TEST_OVERRIDES`): 0068's `$HWIO_STICKER_TEST_DB=DIR` (or its renamed form, D7) and fake
  keychain cover CHESTER rows too.

## Design

### Modules and dependency direction

```
libs/devicedb (renamed from libs/stickerdb, D7)  schema v2: CHESTER tables, ChesterRecord API, passkey seal/open, CHESTER CSV
libs/device    IChesterRecorder (isSaved, saveChester, never, recordSeen, recordConfigWrite) and IPasskeyProvider (findPasskey, savePasskey):
               interfaces only, no Qt SQL; a ChesterIdentity value built from DeviceInfo
app/gui        wires the database into DeviceTabViewModel (watcher answered → recordSeen; passkey requested →
               findPasskey → providePasskey), Saved devices page view models, Settings
app/cli        same wiring in ConsoleLearning and PasskeySource; `hwio chester db …`
libs/mcp_tools recordSeen only (D16); nothing that reads the database
```

`libs/device` never includes the database; the apps own one database object per process (0068 open point: the
QtKeychain adapter is bound to one thread).

### Identity from `info show` (`ChesterIdentity`)

`serial` (u32 from `serial number`; required — a missing, `(unset)` or non-numeric serial means **not saved**),
`product` (`product name`), `hwVariant`, `hwRevision`, `fwName`, `fwVersion`, `bleAddress` (`ble devaddr`, canonical
upper-case MAC, optional), `passkey` (`ble passkey`, kept only if `parsePasskey` accepts it, D12), plus the session's
transport (Bluetooth / J-Link), the host-local Bluetooth id (`BleDeviceId`) when over Bluetooth, and the time. Only the
CHESTER `app` target is recorded; modem targets and other profiles are not.

### Schema v2 (D5 (a), decided 2026-12-11: tables per device type)

0068 and 0075 ship together in 2.1 and the database is renamed before release (D7): `<AppData>/devices/devices.sqlite`,
`libs/devicedb`, `devicedb.*`, `$HWIO_DEVICE_TEST_DB`. No released file exists, so the CHESTER tables can be part of
the first released schema; the v1 → v2 migration is needed only for development files:

| Table | Columns |
|---|---|
| `chester` | `serial INTEGER PK (1…2^32-1)`, `name`, `product`, `hw_variant`, `hw_revision`, `fw_name`, `fw_version`, `ble_address` (indexed, may be empty), `ble_local_id` (this computer's id, macOS UUID; never exported), `first_seen`, `last_seen`, `last_transport`, `passkey BLOB` (sealed), `passkey_state` (`ok` / `failed`) |
| `chester_tag` | `serial`, `tag` (as 0068's `tag`) |
| `chester_never` | `serial INTEGER PK`, `at` (do-not-save list, D6) |
| `chester_log` | `id`, `serial`, `at`, `kind` (`seen-change` / `config-write`), `source` (`gui-console` / `cli` / `mcp` / `batch`), `entries_json` (≤ 16 KiB), `fw` |

- **Passkey sealing:** 0068's `KeyVault`, AAD extended with the device type so a CHESTER ciphertext can never open as
  a STICKER key with the same serial: `"HWSK" ‖ 2 ‖ database id ‖ type "chester" ‖ u32 serial ‖ column "passkey"`
  (format byte 2; STICKER rows keep format 1). Decrypted only on the database thread into a zeroised value, handed to
  `providePasskey`, never to QML, models, logs, `--json`, MCP, CSV without the user's choice, or the diagnostics report
  (the folder is already excluded, 0068).
- **Lookup for pairing:** the agent's request carries only the `BleDeviceId`. `findPasskey(id)` matches `ble_local_id`
  first, then `ble_address` (Linux ids are the MAC, so a CHESTER saved over J-Link with its `ble devaddr` can be paired
  over Bluetooth later without ever having been connected there).
- **Recording rules:** `recordSeen` only updates a saved row; a new row is created only by `saveChester` (the banner's
  Save, `--save`, `db add`, a 0076 run with its option on, CSV import, Set passkey on a new serial). Do-not-save list:
  table `chester_never(serial INTEGER PK, at)`, bounded to 100 000, checked before the banner. For a saved row
  `recordSeen` updates the facts and `last_seen` (at most one write per session
  attach); a change of firmware, variant or address appends a `seen-change` log entry; a passkey from `info show`
  replaces a different saved one (the device is the truth) and clears `failed`.
- **Bounds:** 100 000 CHESTERs (0068's limit per type), 200 log entries per CHESTER plus 0068's retention setting,
  entry ≤ 16 KiB, import file ≤ 16 MiB, queue of 64 requests (0068).

### Threading

All calls go through 0068's database thread and bounded queue. The GUI must never block on the returned
`std::future`: `recordSeen` is fire-and-forget (result logged); `findPasskey` completes on the database thread and is
delivered to the session owner thread as a queued call, within `passkeyTimeout` (60 s, `types.h:76`); a database that
does not answer in 5 s (`busy_timeout`) falls back to today's dialog / prompt. The completion mechanism (a small
`std::future` → queued-signal bridge) is shared with 0068 phase C/D and must be designed once there.

### Change log of configuration writes (D13)

Interface only in this plan: `recordConfigWrite(serial, source, std::span<const ConfigWrite>)` where `ConfigWrite` is
the command line as sent and the device's answer state. Values of commands matching the profile's
`sensitiveCommandPrefixes` (`chester.cpp:158`: LoRaWAN keys, LTE user / password, `ble config passkey`) are stored as
`<redacted>`. A `ble config passkey N` that the device accepted updates the saved passkey (encrypted) instead of
appearing in the log. Plan 0076 is the main writer.

### MCP (D17)

Unchanged rule of ADR-0466: MCP tools that open a CHESTER console may record the connection; no tool or resource
lists, reads or changes the database; no reply contains a saved passkey or anything else from the database.

## Decisions requiring user confirmation

| # | Question | Options | Decision | ADR |
|---|---|---|---|---|
| D1 | Where CHESTERs are saved | **one SQLite database and one "Saved devices" page for STICKER and CHESTER, type filter, same tags, search, CSV import / export** | user, 2026-12-11 | ADR-0511 |
| D2 | Bluetooth passkey | **stored encrypted with the 0068 master key; pairing / connecting needs no typing; never shown again; never over MCP** | user, 2026-12-11 | ADR-0512 |
| D3 | What is saved | **serial, name, Bluetooth address, hardware variant, firmware + version, first and last seen, change log of configuration writes** | user, 2026-12-11 | ADR-0511 |
| D4 | Transports | **CHESTERs connected over J-Link are saved too, not only over Bluetooth** | user, 2026-12-11 | ADR-0511 |
| D5 | Schema shape | (a) tables per device type `chester`, `chester_tag`, `chester_log`; (b) one generic `device(type, serial)` table with STICKER and CHESTER columns. Recommended: **(a)** — 0068's tested code and Manager format stay untouched, serial collisions impossible | **(a)** tables per type (user, 2026-12-11) | ADR-0511 |
| D6 | Saving | (a) automatically on every connect, with a switch in Settings (default on); (b) ask "Save this CHESTER?" on the first connect; (c) only on an explicit "Save". Recommended: **(a)**, as 0068 saves every STICKER read | **(b) ask on the first connect**: non-modal banner [Save] [Not now] [Never for this device] (do-not-save list keeps only the serial), Settings switch "Ask to save CHESTERs"; CLI only with `--save` / `db add`; 0076 one option per run (user, 2026-12-11) | ADR-0511 |
| D7 | Names now that the database is not STICKER-only | (a) rename before 2.1 ships: `<AppData>/devices/devices.sqlite`, `libs/devicedb`, error ids `devicedb.*`, test override `$HWIO_DEVICE_TEST_DB` (no migration: 0068 is unreleased); (b) keep 0068's names. Recommended: **(a) if 0068 and 0075 ship together**, else (b) | **(a) rename before 2.1** (0075 ships in 2.1 with 0068) (user, 2026-12-11) | ADR-0511 |
| D8 | CHESTER CSV format | (a) separate CHESTER file: `serial,name,tags,ble_address,product,hw_variant,hw_revision,fw_name,fw_version,first_seen,last_seen[,ble_passkey]`, import tells the type from the header; (b) one combined file with a `type` column (breaks the Manager format of ADR-0350). Recommended: **(a)**; *All* exports two files | **(a)** (user, 2026-12-11) | ADR-0511 |
| D9 | Passkey in the CSV export | (a) asked at each export, like STICKER keys ("With passkeys — plain text"), off by default; (b) never exported. Recommended: **(a)**, so plan 0076 can pair on a second computer | **(a)** asked at each export, off by default (user, 2026-12-11) | ADR-0512 |
| D10 | Which passkeys are saved | `ble passkey` of `info show` (J-Link or Bluetooth), a passkey typed in the Linux dialog / CLI prompt after pairing succeeded, Set passkey…, CSV import, accepted `ble config passkey`. Recommended: **all five**, with the switch "Save Bluetooth passkeys" (default on) | **all five**, with the switch, only for saved CHESTERs (user, 2026-12-11) | ADR-0512 |
| D11 | Windows and macOS, where the app cannot answer the pairing dialog | (a) passkey saved but unused there (pairing as today); (b) a "Copy passkey" button next to the pairing hint (clipboard cleared after 30 s; still never displayed); (c) own WinRT custom pairing on Windows (new vendor code, separate plan). Recommended: **(a) now, (c) as a follow-up plan if Windows batch config needs it**; (b) bends "never shown again" | **(a) now; (c) own Windows pairing as a later plan if needed** (user, 2026-12-11) | ADR-0512 |
| D12 | Saved passkey rejected; non-numeric passkey | Recommended: one automatic attempt per connect; on failure mark `failed`, show the dialog on the next attempt, overwrite on success. A `ble passkey` value that `parsePasskey` rejects (PIB allows 16 alphanumerics, ADR-0084) is not saved | as recommended (user, 2026-12-11) | ADR-0512 |
| D13 | What a "configuration write" log entry is | (a) only writes made by Monitor features (plan 0076); (b) also `… config …` commands typed in the console (GUI, CLI) and sent by MCP, sensitive values redacted; (c) a diff of `config show` before / after. Recommended: **(b)**, (c) left to 0076 | **(b)** (user, 2026-12-11) | ADR-0513 |
| D14 | CLI names | (a) `hwio chester db …` (like `hwio sticker db …`); (b) one `hwio db … --type chester`. Recommended: **(a)** | **(a)** (user, 2026-12-11) | ADR-0511 |
| D15 | Use of the saved data while connecting | saved name in the device bar and the Bluetooth scan list; **Connect via Bluetooth** on the page. Recommended: **all three** (connect by saved address is what 0076 needs anyway) | **all three** (user, 2026-12-11) | ADR-0513 |
| D16 | Who records | (a) GUI consoles and CLI `console` commands (where `info show` already runs); (b) also `… command`, flashing and MCP tools by an extra `info show`. Recommended: **(a)** plus MCP console tools that already run in a GUI tab; no extra shell queries | **(a)** + MCP console tools in a GUI tab (user, 2026-12-11) | ADR-0511 |
| D17 | MCP and existing passkey exposures | database: no MCP access (ADR-0466 extended). Existing `read_pib` returns `ble_passkey` from the device (`target_tools.cpp:845`): (a) unchanged; (b) redact it in MCP replies. Recommended: **(b)** in this plan, since D2 says "never over MCP" | **(b)** redact `ble_passkey` in MCP (user, 2026-12-11) | ADR-0512 |
| D18 | Retention of CHESTER rows | (a) kept until deleted; (b) forget CHESTERs not seen for N days. Recommended: **(a)**; the change log follows 0068's retention | **(a)** (user, 2026-12-11) | ADR-0511 |
| D19 | Bluetooth address privacy | stored locally, in the CSV export and on the page; never in MCP, logs above debug, or the diagnostics report. Recommended: **as stated**; macOS local ids never exported | as stated (user, 2026-12-11) | ADR-0512 |

## Implementation steps

Prerequisite: plan 0068 phase B merged; phase C's database wiring and the future → queued-signal bridge available.

- [x] 1 ADRs written at approval (ADR-0511 … ADR-0513, 2026-12-11).
- [ ] 1b D7 renames applied on the 0068 branch first (`libs/devicedb`, `devices/devices.sqlite`, `devicedb.*`,
      `$HWIO_DEVICE_TEST_DB`, page "Saved devices").
- [ ] 2 `libs/device`: `ChesterIdentity::fromInfo(DeviceInfo)` (serial rules, address canonicalisation, passkey parse);
      `IChesterRecorder`, `IPasskeyProvider`; tests with real and old `info show` fixtures, `(unset)`, junk.
- [ ] 3 Database: schema v2 migration, `chester` tables, `recordSeen`, rename / tags / delete, passkey seal / open
      (AAD format 2), `findPasskey` by local id then address, `recordConfigWrite` with redaction, bounds and retention;
      tests incl. migration from a v1 file, STICKER and CHESTER with the same serial, moved ciphertext fails, newer
      schema refused.
- [ ] 4 CHESTER CSV import (plan / review / apply) and export (with / without passkeys) per D8 / D9; tests.
- [ ] 5 GUI wiring: `DeviceTabViewModel` → on `DeviceInfoWatcher::answered`: saved → `recordSeen`; unknown and not on
      the do-not-save list → the Save banner (D6); `chester_never` list; passkey request → saved
      passkey → `providePasskey`, fallback to the dialog; saving a typed passkey after success; `failed` marking;
      saved name in the device bar and scan list.
- [ ] 6 Saved devices page: type filter, CHESTER columns and actions, Set / Forget passkey, Connect via Bluetooth;
      import / export views; Settings section and switches; ViewModel and Qt Quick tests (no passkey in any model or
      QML property; 960 × 600 in Czech).
- [ ] 7 CLI: `ConsoleLearning` updates saved CHESTERs and saves with `--save`; `db add`, `db never`; `PasskeySource` uses the saved passkey; `hwio chester db …`; end-to-end tests
      with fake BLE (`HWIO_FAKE_BLE_SCENARIO`) and fake J-Link scenarios.
- [ ] 8 MCP: record from console tools; `read_pib` redaction if D17 (b); test that no MCP reply contains a passkey.
- [ ] 9 Texts in cs / de / pl / sk (0 unfinished), glossary ("Saved devices", "passkey"), docs in five languages
      (`bluetooth.md`, the saved-devices page, `cli.md`, `mcp.md`), `CLAUDE.md` Commands.

## Tests and verification

- Unit: identity parsing; save rules (banner shown once per connect for an unknown CHESTER, never for a saved or
  do-not-save one; Not now stores nothing; an unsaved CHESTER's typed passkey is not saved); schema v2 migration; passkey seal / open and tamper; lookup by local id / address; recording
  rules (one write per attach, passkey from the device replaces a saved one); change-log redaction; CSV round trip.
- Fake BLE (Linux agent path): unpaired device + saved passkey → paired without a dialog; wrong saved passkey →
  `ble.pairing_failed` with the new cause, `failed` set, dialog next time; no saved passkey → today's behaviour.
- Fake J-Link: `chester app console` saves the CHESTER with its `ble devaddr` and passkey; a later fake BLE pairing of
  that address uses it.
- Security checks as tests: no passkey in logs, `--json`, MCP replies, QML properties, console files, report CSV or the
  diagnostics zip; the passkey dialog is never prefilled with a saved value (it is answered or shown empty-default).
- No test touches the real keychain or the user's database (0068 test overrides).
- `linux-debug`, ASan + UBSan, TSan (database thread, the passkey path across threads), clang-tidy zero findings,
  clang-format, qmllint, `check_translations`, `tools/check-lfs.sh`, `tools/check-includes.sh`.
- Manual with hardware (user): CHESTER with a non-default passkey connected over J-Link, then paired over Bluetooth on
  Linux without typing; Windows and macOS: CHESTER saved over Bluetooth, pairing unchanged (D11).

## Risks and open points

1. **"No typing" holds on Linux only** unless D11 (c) is done; on Windows and macOS the user still types the passkey
   in the OS dialog.
2. Storing passkeys reverses ADR-0084 / ADR-0471 / the comment in `types.h:72-74`; every place that says "never
   stored" (code comments, docs `bluetooth.md`) must be updated with the ADRs.
3. 0068 and 0075 must ship together in 2.1 (D7); if 0075 slips, the rename and the schema must be reconsidered.
4. 0068 phases C–E are not done; this plan's GUI and CLI steps depend on them and on a shared non-blocking
   future bridge.
5. `ble devaddr` may differ from the address the computer sees if a firmware uses a random private address; then only
   `ble_local_id` matches (after one Bluetooth connection). To be checked on hardware.
6. Old firmware without `ble passkey` / `ble devaddr` in `info show`: CHESTER is saved without them.
7. The passkey is still visible on the device side (`info show` on screen, `info ble-passkey`); this plan protects the
   stored copy only.
