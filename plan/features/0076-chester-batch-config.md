# 0076 — CHESTER batch config

- **Status:** Draft
- **Milestone:** not set (the user orders the new plans at approval, 2026-12-11)
- **Author:** Claude, for Matej Strnad, 2026-12-11 (interview of 2026-12-11)
- **Related ADRs:** builds on ADR-0175 (shared command end rule), ADR-0104 (prompt / silence rule), ADR-0186 and
  ADR-0426 (device secrets in files), ADR-0440 (device information file), ADR-0479 and ADR-0481 (paced batch,
  suspected errors), ADR-0235 (BLE list order), ADR-0471 (own BlueZ pairing agent), ADR-0359 (user modes),
  ADR-0457 (tools are pages; on branch `strnad/sticker-support-c12656`), ADR-0465 (STICKER batch change: read,
  compare, write differences; on branch `strnad/impl-0068-stickerdb`). New ADRs at approval.
- **Depends on:** plan 0072 (`CommandSequence`, `parseCommandText`, `shellErrorPatterns`; branch
  `strnad/impl-0072-console-paste`, In progress); plan 0075 (saved CHESTERs and their Bluetooth passkeys; Draft,
  written in parallel) for Bluetooth without typing a passkey; plan 0068 (page design only, branch
  `strnad/impl-0068-stickerdb`). Related: plan 0077 (same command on many CHESTERs).

## Context

The user asked (2026-12-11): *"batch support for CHESTER"*. In the interview the work was split into three plans,
config first:

1. **This plan — batch config, "like 0068":** choose the configuration settings to change, then take CHESTERs one
   after another; each is read, compared and changed only where it differs; one result row per device.
2. Same command on many CHESTERs — plan 0077.
3. Production flashing was dropped: *"maybe ignore it for now, just support batch operations in support, and what
   customer maybe want"*. The audience is support staff and customers. Whether customers want a batch
   **firmware update** is an open question (D11), not decided here.

How the next CHESTER joins the run (user, 2026-12-11):
- **Bluetooth:** the user ticks the CHESTERs to change in the scan list; Monitor works through them.
- **J-Link:** replug detection. The run waits until a *different* CHESTER is detected (a new device serial number
  after the cable was moved) and starts it automatically.
- The option "the nearest unseen Bluetooth CHESTER automatically" was not chosen.

### What exists today (verified 2026-12-11)

- **Monitor has no structured model of CHESTER configuration.** There is no parser of `config show`, no list of
  settings, no form and no `config set` code in `libs/`, `app/gui` or `app/cli`.
  - `config show` appears only as one of the device information file commands (`infoFileCommands`,
    `libs/device/src/profiles/chester.cpp:166`). `DeviceInfoCollector` keeps its answer as raw lines
    (`libs/device/include/hwio/device/device_info_file.h:52-57`).
  - The secrets of setter commands are listed for redaction (`appSensitiveCommands`, `chester.cpp:156-159`:
    `lrw config appkey|nwkskey|appskey`, `lte config username|password`, `ble config passkey`).
  - Remote support refuses some setters (`remoteRefusedSetters`, `libs/device/include/hwio/device/profile.h:225`).
  - The console learns the shell's command tree from `help` / `-h` (`command_tree.h`) for completion only.
- **Firmware behaviour** (chester-sdk `subsys/ctr_config/ctr_config.c`, local checkout at `99ad9897`):
  - `config show` calls every module's show callback. Each setting prints as a **replayable setter line**,
    `<module> config <name> <value>` (`ctr_config_show_item`, lines 152-196). Ints print as `%d`, floats as
    `%.2f`, bools as `true`/`false`, enums and strings quoted (`"lte"`), hex as lower-case digits without spaces.
    Example: `app config interval-report 1800`.
  - Every current application (clime, current, control, demo, motion, range, scale, serial, wmbus) and the
    subsystems (lte, lte_v2, lrw, lrw_v2, ble, cloud, power, radon, ble_tag) use this function. The
    `_legacy` applications have their own printers.
  - `<module> config <name> <value>` sets the live value. A bad value prints `Invalid range` / `Invalid format` /
    `invalid option` / `value too long` (lines 236-370).
  - **An unknown name prints the help list and returns 0** (lines 446-470). No error text, so success can only be
    proven by reading the value back.
  - `config save` saves and **reboots cold** (`cmd_save` → `save(true)` → `sys_reboot`, lines 46-60, 548-560).
    Until then, setters change the live values only.
- **Building blocks:**
  - `ShellQueryQueue` runs silent queries, not shown in the console (ADR-0175; `shell_query.h`).
  - `DeviceInfoWatcher` asks `info show` on every Connected (`device_info_watcher.h`). `DeviceInfo::deviceSerial()`
    gives the CHESTER serial number (`device_info.h:43`).
  - `otherDevice()` treats two identities as different devices only when both serials are known and differ; an
    empty serial is never a change (`firmware_identity.h:39-42`).
  - J-Link sessions re-attach automatically after the target's power returns (`session_worker.cpp:637-660`).
  - `BleScanner` has a 256-device bound and smoothed RSSI (`libs/hw/ble/include/hwio/hw/ble/ble_scanner.h:67`,
    ADR-0235). The GUI picker is `app/gui/src/viewmodels/ble_picker_view_model.h`.
  - The BLE passkey is asked per pairing (`ble_session.h:129-134`, ADR-0471).
  - CHESTER over RTT has no shell prompt (`chester.cpp:201`); over BLE the prompt is `bt_nus:~$ ` (`chester.cpp:281`).
- **Plan 0072** (branch `strnad/impl-0072-console-paste`) adds `parseCommandText` (1 MiB, 10 000 lines, 4096 B
  per line) and `CommandSequence` (waits for each reply; 2 s per command in the GUI, ADR-0479). On RTT, a setter
  without output waits the full timeout.
- **Plan 0068** (STICKER batch, Approved, phase A not built) gives the page design reused here: result rows,
  counters, an optional sound, a report CSV, at most 1000 rows, and Stop.

## Goals / Non-goals

**Goals**
1. A **Batch config** page: step 1 *What to change* (a set of settings), step 2 *Run* (CHESTERs one after another,
   one row each).
2. For each CHESTER: read `config show`, compare the chosen settings, send setters only for those that differ,
   read back to confirm, then `config save`. A CHESTER already set is not saved or restarted.
3. Bluetooth: a ticked list from the scan. J-Link: automatic start when a different CHESTER is detected on the
   chosen probe.
4. A report CSV with no secrets; texts in en, cs, de, pl, sk; a CLI command on the same backend.

**Non-goals**
- Production flashing, PIB/UICR writing (dropped by the user).
- Arbitrary commands on many devices (plan 0077).
- A firmware update in a batch (D11, open).
- Remote support sessions as batch targets (no silent writes to a customer's device, plan 0044).
- Running several devices at the same time (D9).
- Legacy (`_legacy`) applications whose `config show` is not in setter-line form: their rows fail (see errors).

## User experience

### Where (D7)

Recommended: a global page **Batch config** in the rail, like Settings, reachable without a device tab, with its
own sessions. ADR-0457's "tools are pages" applies: the run continues when the user switches pages.

### Step 1 — What to change (representation, D1)

Recommended form: a list of **setting lines**, each `<module> config <name> <value>` with a tick, value editable
in place:
- **Read from a CHESTER…** — connect one device (J-Link or Bluetooth), run `config show`, list every line
  unticked. The user ticks the lines to apply and may edit values.
- **Paste** or **Open file…** — text with one setter per line (the format of `config show`, the 0063 information
  file's `### config show` section, or an Excel column). Parsed with `parseCommandText` (comments and empty lines
  skipped).
- **Save as file…** — writes the ticked lines (UTF-8, LF), so a set can be reused or sent to a customer.
- Lines that are refused, with the line number shown: anything that is not `<module> config <name> <value>`; a
  name with `*`; `config save` / `config reset` (the run adds the save itself); a second line for the same
  setting. Secret settings (`appSensitiveCommands`) follow D5.
- Summary: "4 settings will be checked on every CHESTER." Start is disabled while the list has an error or no
  tick. At most 200 settings per run (D10).

### Step 2 — Run

- **Bluetooth:** the scan list with ticks (ordered as in ADR-0235; "Show all devices" off). The user ticks
  CHESTERs and presses **Start**. Rows appear in the ticked order. More can be ticked while the run is going;
  they are added to the end.
- **J-Link:** choose the probe (the probe list; probes used by a tab are shown "In use (tab 2)" and cannot be
  chosen, D8). Text: "Connect the first CHESTER to the J-Link." When a CHESTER with a serial number not yet in this
  run is detected, a row starts by itself. After its result: "Move the cable to the next CHESTER." The restart
  after `config save` and a CHESTER connected again are recognised by their serial numbers and start nothing (D3).

Each CHESTER gets a row (serial number, name if known, firmware, result):

| Row state | Text |
|---|---|
| connecting / reading | "Connecting…" / "Reading the configuration…" |
| unchanged | "Already has these settings." |
| written | "Changed N settings and saved. The CHESTER restarts." |
| missing settings | "This CHESTER has no setting `app config X` (firmware NAME VERSION). Nothing was changed." (D4) |
| failed | the `hwio::Error` message and what to do (rejected value, not confirmed, disconnected, passkey) |

- Counters: "Changed 12 · Already set 3 · Failed 1". A colour mark and an optional sound per result (one setting
  shared with plan 0068 if that lands first; otherwise "Batch result sound" in Settings).
- Row action **Check again** reads that CHESTER again (J-Link: when it is the one connected; Bluetooth: queues it).
- **Stop** ends the run after the current step. A device stopped before `config save` keeps unsaved live values
  until its next restart; the row says "Stopped before saving — the changes are lost when the CHESTER restarts."
- **Export report…** writes a CSV: `serial,name,firmware,transport,result,changed_settings,error_id,time`. Changed
  settings are listed by name only (`app config interval-report`); values of secret settings never appear.
- At most 1000 rows per run; then the run stops with "The run has 1000 CHESTERs; export the report and start a new
  run."

### Errors (new stable ids, texts in five languages, troubleshooting anchors)

| Code | Message | Cause | What to do |
|---|---|---|---|
| `chester.config_unreadable` | The configuration of this CHESTER could not be read. | `config show` gave no setter lines (old or `_legacy` firmware) or no answer. | Update the application firmware, or change the settings in the console. |
| `chester.config_missing_setting` | This CHESTER does not have the setting X. | Another application or firmware version. | Use a set of settings made for this firmware. |
| `chester.config_rejected` | The CHESTER rejected the value of X. | The value is out of range or has the wrong format (device text). | Fix the value in step 1. |
| `chester.config_not_confirmed` | The new value of X was not confirmed. | Read back after writing shows another value. | Check again; if it repeats, set it in the console. |

Existing codes are used for connection problems (`target.not_connected`, `ble.pairing_failed`, `probe.*`).

## CLI

Name open (D12). Recommended: one command under `chester`, with the transport as an option:

```
hwio chester batch config --settings FILE (--jlink [--probe SERIAL] | --ble ID... | --ble-name N...)
                          [--count N] [--report FILE] [--timeout S] [--json] [--yes]
```

- `--settings FILE` uses the same parser and rules as step 1. `-` reads stdin.
- `--ble` takes devices in the given order. `--jlink` waits for CHESTERs as the GUI does and ends on Ctrl+C or
  after `--count` devices.
- Prints one line per CHESTER. `--json` gives one object per line (NDJSON) with the report's fields.
- Exit code: 0 when every device ended unchanged or written; otherwise the category of the worst failure.
- `--yes` skips the confirmation "Change up to N settings on every CHESTER? [y/N]".
- `hwio chester app config show [--json]` (new, read only) prints the parsed setter lines of one CHESTER, so a set
  can be made from the command line.

## Design

### Modules

```
libs/device   ConfigLine / ConfigSet (parse, normalise, compare; pure)
              ChesterConfigRun (one device: read, compare, write, read back, save), owner thread of the session
              BatchConfigRun (the queue of devices, rows, counters, report; transport-independent)
              JLinkArrivalWatcher (J-Link: serial-number change on one probe)
app/gui       BatchConfigViewModel (+ row list model), settings-set model, BatchConfigPage.qml
app/cli       chester batch config, chester app config show
```

No QtGui in `libs/device`. The page is presentation only (ADR-0003).

### Config lines (D1, D2)

```cpp
// hwio/device/config_set.h
struct ConfigLine {            // "<module> config <name> <value>"
    std::string module;        // "app", "lte", "lrw", "ble", ...
    std::string name;          // "interval-report"
    std::string value;         // as written; quotes kept
    [[nodiscard]] std::string key() const;   // "app config interval-report"
};
[[nodiscard]] Result<std::vector<ConfigLine>> parseConfigLines(std::string_view text);   // step 1 rules
[[nodiscard]] std::vector<ConfigLine> parseConfigShow(std::span<const std::string> lines); // tolerant: skips others
[[nodiscard]] bool sameValue(std::string_view a, std::string_view b) noexcept;            // D2
```

Recommended comparison (D2): strip one pair of surrounding quotes. If both values are numbers, compare numerically
with a tolerance of 0.005 (the `%.2f` print). Hex compares case-insensitively. Otherwise compare exactly.

### One device (`ChesterConfigRun`)

1. On Connected, `info show` (the `DeviceInfoWatcher` answer) gives the serial number and firmware.
2. `config show` as a silent query (`ShellQueryQueue`, 10 s, ShellQuery bounds), parsed.
3. Every chosen setting must be in the answer, else `chester.config_missing_setting` (D4: nothing is written).
4. No differences → **unchanged** (no save, no restart).
5. Send each differing setter as a silent query (pacing D6). A reply matching the profile's `shellErrorPatterns`
   (plan 0072) → `chester.config_rejected` with the device text; the run stops for this device, before saving.
6. `config show` again. Every written setting must now match, else `chester.config_not_confirmed`.
7. `config save`. Do not wait for the restart (D3); the result is **written**.

Secrets: values of `appSensitiveCommands` settings are compared and sent but are never in a row, the report, a log
line or `--json` (D5). The console log of the batch session uses the existing redaction (ADR-0186).

### Joining the run

- **Bluetooth:** a queue of ticked device ids. Each one: open a `BleSession`, run, close, next. The passkey comes
  from the saved CHESTERs of plan 0075 (D13). Without one, the run asks for it in the row (inline field, ADR-0457
  rule 4) and continues with the next device meanwhile.
- **J-Link:** one `DeviceSession` on the chosen probe with auto-reconnect on, held for the whole run.
  `JLinkArrivalWatcher` listens for Connected, takes `info show`, and starts a device when its serial number is not
  in the run's seen set. A serial number already in the set (the restart after `config save`, or the same CHESTER
  connected again) starts nothing. A CHESTER without a serial number: D3.
- One device at a time (D9). The batch session holds the probe lock and the registry slot like a tab, so a tab and
  the batch never share a probe (D8).

### Threading and bounds

- Everything runs on the owner thread of the session (the GUI thread, or the CLI event loop), like
  `DeviceInfoCollector`. No new threads. Each next step is started by a zero-length queued call, never recursively
  from a signal.
- Bounds: 200 settings per set, 1000 rows per run, a seen set of at most 1000 serial numbers, ShellQuery's
  2 000 lines and 256 KiB per answer, a settings file of at most 1 MiB (the 0072 limits).

### MCP (D14)

Recommended: no new tool, and the batch is not exposed. The existing `send_command` stays the only write path for
AI clients.

## Decisions requiring user confirmation

| # | Question | Options | Decision | ADR |
|---|---|---|---|---|
| D0a | Scope | batch config first, same command = 0077, production flashing dropped | **Config first; 0077 separate; flashing dropped** (user, 2026-12-11) | at approval |
| D0b | How the next CHESTER joins over Bluetooth | ticks in the scan list / nearest unseen automatically | **Ticks in the scan list** (user, 2026-12-11) | at approval |
| D0c | How the next CHESTER joins over J-Link | replug detection by a new device serial / manual Next | **Replug detection, starts automatically** (user, 2026-12-11) | at approval |
| D0d | Per device | read, compare, change only what differs, one row each (like 0068) | **As 0068** (user, 2026-12-11) | at approval |
| D1 | How "what to change" is represented | (a) setter lines `<module> config <name> <value>` from a reference CHESTER, paste or file; (b) a form per application (from `help` ranges or a built-in list); (c) named templates stored in Monitor | **open** — recommend (a): the firmware prints exactly this form, so no per-application model is needed; (c) can be added later on top of (a) | at approval |
| D2 | Value comparison | exact text / normalised (quotes, numbers ±0.005, hex case) / read back only | **open** — recommend normalised + read back | at approval |
| D3 | J-Link: CHESTER without a serial number; the same CHESTER again | fail the row / treat each new attach after power loss as new; again = nothing / run again | **open** — recommend: no serial → row failed "cannot tell CHESTERs apart"; same CHESTER → nothing, the **Check again** row action | at approval |
| D3b | After `config save` | move on (as 0068 D14) / wait for the restart and read again | **open** — recommend move on: the read-back before saving proves the values | at approval |
| D4 | A chosen setting missing on a device | fail the row, write nothing / write the settings it has | **open** — recommend fail, write nothing | at approval |
| D5 | Secret settings (LoRaWAN keys, LTE user / password, BLE passkey) in a set | refused / allowed, hidden in rows and reports | **open** — recommend allowed, hidden everywhere, shown as "•••" in step 1 after entry | at approval |
| D6 | Setter pacing on RTT (no prompt) | ADR-0479 rule, 2 s per setter without output / next setter after echo + 300 ms quiet, relying on the read-back | **open** — recommend echo + quiet: 10 setters take about 3 s, not 20 s | at approval |
| D7 | Where the page lives | global rail page / a page of a device tab | **open** — recommend global page with its own sessions | at approval |
| D8 | Probe or Bluetooth device used by a tab | not selectable / borrow the tab's session | **open** — recommend not selectable ("In use (tab 2)") | at approval |
| D9 | Several devices at once | one at a time / several J-Links or Bluetooth links in parallel | **open** — recommend one at a time | at approval |
| D10 | Bounds | 200 settings, 1000 rows | **open** — recommend as listed | at approval |
| D11 | Batch firmware update for customers | in a later plan / never / with this plan | **open** — not decided by the user; recommend: ask support whether customers request it, then a separate plan | — |
| D12 | CLI name | `hwio chester batch config` / `hwio chester app batch-config` + `hwio ble batch-config` | **open** — recommend `hwio chester batch config` with `--jlink` / `--ble` | at approval |
| D13 | Bluetooth passkey without a saved one (plan 0075) | ask in the row / try 123456 first / skip | **open** — recommend saved (0075), else ask in the row; never guess | at approval |
| D14 | MCP | none / read-only `config show` tool / full batch tool | **open** — recommend none | at approval |
| D15 | User mode (ADR-0359) | every mode / Advanced and Expert | **open** — recommend every mode (customers are a target) | at approval |
| D16 | Results saved per CHESTER | only the report / also in the plan-0075 database (last result, changed setting names) | **open** — recommend also in 0075 when it exists | at approval |

## Implementation steps

- [ ] S1 `config_set.h`: `parseConfigLines`, `parseConfigShow`, `sameValue`; unit tests with real `config show`
      output of clime, current, lrw_v2 and ble (quotes, floats, hex, wildcard and save refused, duplicates, line
      numbers in errors, limits).
- [ ] S2 `ChesterConfigRun` on the fake console session: unchanged, written, rejected, unknown name (help list →
      not confirmed), missing setting, disconnect before save, stop before save, secrets never in results.
- [ ] S3 `BatchConfigRun` (queue, rows, counters, 1000-row bound, report CSV writer through `QSaveFile`).
- [ ] S4 `JLinkArrivalWatcher` with the fake J-Link library: new serial starts, restart after save does not, same
      CHESTER again does not, no serial (D3), probe lock held.
- [ ] S5 Bluetooth queue with the fake BLE scenario: ticked order, add during the run, passkey from 0075 or the
      row field (D13), pairing failure as a row.
- [ ] S6 GUI: `BatchConfigViewModel`, settings-set model (read from a CHESTER, paste, file, save), row model,
      `BatchConfigPage.qml`, rail entry, sound setting; Qt Quick and ViewModel tests (960 × 600 in Czech).
- [ ] S7 CLI `hwio chester batch config` and `hwio chester app config show`; end-to-end tests with the fake J-Link
      and fake BLE (`--json` never has a secret value).
- [ ] S8 Errors (4 ids), translations cs / de / pl / sk (0 unfinished, glossary terms "batch", "setting"),
      troubleshooting anchors in five languages, user docs (new page "Batch config"), `cli.md`, CLAUDE.md
      Commands line.
- [ ] S9 Verification (below).

## Tests and verification

- Unit tests for S1–S5 on the fake console session, the fake J-Link library (with a scenario that changes the
  `info show` serial after a power drop) and `HWIO_FAKE_BLE_SCENARIO`.
- Security checks as tests: no secret value in a row, the report CSV, `--json`, a log line or a QML property.
- `linux-debug`, `linux-asan`, `linux-tsan`, `linux-tidy` with zero findings, clang-format, `all_qmllint`,
  `check_translations`, `tools/check-includes.sh`, `tools/check-lfs.sh`. All builds run with
  `nice -n 19 ionice -c 3`, at most 5 jobs and at most 3 streams, one preset at a time per stream.
- HIL (`HWIO_HIL=1`, CHESTER + J-Link):
  - 2 CHESTERs, one already set, the cable moved by hand;
  - the restart after `config save` does not start a second row;
  - `config show` after the restart shows the new values.
- Manual (user):
  - Bluetooth batch of 3 CHESTERs with saved passkeys and one without;
  - a set pasted from Excel;
  - a set read from a reference CHESTER, run on another application firmware (missing setting row);
  - Linux, Windows and macOS.

## Risks and open points

1. **An unknown setting gives no error text** (the firmware prints the help and returns 0); only the read-back
   catches it. A firmware that changes the `config show` format breaks the compare; the row then fails with
   `chester.config_unreadable`, never writes blindly.
2. **Unsaved live values**: a failure or Stop after some setters leaves those values active until the next
   restart. Recommended: no automatic `config reset` (it would erase every setting); the row says so.
3. **Restart detection** relies on `info show` giving a serial number; a slow boot can delay the next row by the
   `info show` timeout.
4. Plan 0072's `CommandSequence` / `shellErrorPatterns` and plan 0068's batch page are on other branches, not
   merged. Whichever lands first builds the shared row / counter / sound / report pieces; the other reuses them.
   The order is to be set at approval.
5. A customer's set may contain a value valid for one firmware version and out of range for another; the row
   shows the device's own text.
6. Plan 0075 (saved CHESTERs) is a parallel Draft; Bluetooth without saved passkeys means one prompt per device.
7. `_legacy` applications are not supported in a batch; how many customers still run them is unknown.
