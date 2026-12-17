# 0077 — Same command on many CHESTERs

- **Status:** Draft
- **Milestone:** not set (the user orders the new plans at approval, 2026-12-11)
- **Author:** Claude, for Matej Strnad, 2026-12-11 (interview of 2026-12-11)
- **Related ADRs:** builds on ADR-0479 (one runner that waits for each command's reply), ADR-0481 (suspected
  errors are marked and the run continues), ADR-0478 (paste confirmation), ADR-0480 (CLI `command` paced per line,
  `--file`), ADR-0175 (CommandCapture), ADR-0104 (end of a reply: prompt or silence or timeout), ADR-0186 /
  ADR-0416 / ADR-0426 (console redaction), ADR-0043 (window layout, device tabs ≤ 8), ADR-0079 / ADR-0080 /
  ADR-0031 (ConsoleSession facade, worker threads), ADR-0101 (MCP consent seam), ADR-0359 (user modes),
  ADR-0457 (tools are pages; branch `strnad/impl-0068-stickerdb`). Amended: ADR-0043 (if the page is global, see D4),
  plan 0045's mode table (D12), plan 0072 D7 for MCP (only if D10 goes that way). New ADRs at approval.
- **Depends on:** plan 0072 (`CommandSequence`, `parseCommandText`, `shellErrorPatterns`), on branch
  `strnad/impl-0072-console-paste` (status In progress; not on this branch yet).

## Context

The user asked (2026-12-11), as part of "batch support for CHESTER", split into its own plan: several CHESTERs are
connected at the same time (several J-Links and/or Bluetooth). Send **one command or script** to all of them and
**compare the replies**. Scale and UI: **"Up to 8, one table"**: up to 8 connected CHESTERs (today's session
limit), one input line, one table with a row per device showing its reply and its OK / error state, and a link to
that device's tab. The audience is support staff and customers. Production flashing is out of scope (dropped by the
user for now).

What exists today (verified 2026-12-11):

| Fact | Where |
|---|---|
| At most 8 sessions in a process, J-Link and BLE together (`internal.session_limit`) | `libs/device/include/hwio/device/session_registry.h:118` (`maxSessions = 8`), check at `libs/device/src/session_registry.cpp:126` |
| The GUI has at most `maxTabs = maxSessions` device tabs; one session per tab | `app/gui/src/viewmodels/device_tab_list_model.h:45`, `device_tab_view_model.h:7-31` |
| A console is a `ConsoleSession` QObject facade on the GUI (owner) thread; each transport has its own worker (J-Link session thread, shared BLE thread) | `libs/device/include/hwio/device/console_session.h:1-11` |
| The CLI's MCP provider already holds several sessions in one process | `app/cli/src/cli_device_provider.h:6-8` |
| One command and its reply: `CommandCapture`, observe mode (lines stay in the console log) or silent mode (`ShellQuery`) | `libs/device/include/hwio/device/command_capture.h:1-31`, `shell_query.h:1-13` |
| Default capture: timeout 2 s, silence 300 ms, ≤ 2000 lines, ≤ 256 KiB | `command_capture.h:63-72` |
| Several commands, each after the previous reply: `CommandSequence` with `stepFinished(SequenceStep, lines)`, `suspectedError`, `truncated`, `echoSeq` | branch `strnad/impl-0072-console-paste`: `libs/device/include/hwio/device/command_sequence.h:75-82, 94-133` |
| One parser for pasted text, batch files and CLI `--file` (≤ 1 MiB, ≤ 10 000 commands, ≤ 4096 B each) | same branch: `libs/device/include/hwio/device/command_text.h:1-45` |
| CHESTER error patterns (`error`, `command not found`, `invalid`, `failed`, `unknown`) | same branch: `libs/device/src/profiles/chester.cpp:166`, `profile.h:228, 255` |
| CHESTER over RTT has no shell prompt (a reply ends by silence or timeout); over BLE the prompt is `bt_nus:~$ ` | `libs/device/src/profiles/chester.cpp:201, 281` |
| Secrets in files: `ConsoleRedaction` per `ConsoleLine` with its direction, by the profile and target (`sensitiveCommandPrefixes`, `sensitiveOutputKeys`, `sensitiveOutputPrefixes`); the screen and Copy show lines unchanged | `libs/device/include/hwio/device/console_redaction.h:1-16`, `profile.h:181` |
| Observe-mode captures do not exclude each other on one session: a second command's echo inside a reply only sets `interleaved` | `command_capture.h:12-13` |
| A tab is `Busy` while one page runs an operation; the console's batch and input are disabled then | `device_tab_view_model.h:16-19, 180-186`, `console_view_model.h:24-26` |
| A device's serial number comes from `info show` (`DeviceInfo::deviceSerial`); the tab's `deviceInfo` map exposes only firmware name and version today | `libs/device/include/hwio/device/device_info.h:38-42`, `app/gui/src/viewmodels/device_tab_view_model.cpp:1022-1031` |
| MCP `send_command` has no consent category (no tool in `console_tools.cpp` sets `.consent`), and there is **no read-only command allowlist** for the shell. The only command gate is for remote tabs (`refusedFromRemote`) | `libs/mcp_tools/src/tools/console_tools.cpp:785`, `libs/mcp/include/hwio/mcp/consent.h:29-40`, `libs/device/include/hwio/device/profile.h:219-227, 368` |
| Only Settings is a global page on this branch; STICKER templates (another global page) live on the STICKER branches | `app/gui/src/pages/flash_settings_pages.cpp:100`, ADR-0457 |
| CLI device selection: J-Link `-n,--jlink-sn` (one), BLE `-a/--address` or `--name` (exactly one) | `app/cli/src/probe_options.cpp:18`, `app/cli/src/ble_commands.cpp:715-723` |

So everything needed for **one device** exists (once 0072 is merged). What is missing is the fan-out over several
sessions, a result table, a comparison, and an export that hides secrets.

## Goals / Non-goals

**Goals**
1. Send one command, or a script of several lines (0072 parsing and pacing rules), to the chosen connected CHESTERs
   (≤ 8, J-Link and Bluetooth mixed) with one action.
2. One table, one row per device: device name / serial, transport, state (OK / looks like an error / no reply /
   not sent / failed / stopped), the reply, and a link that opens that device's tab at the console line.
3. Compare the replies: identical replies are visible at a glance (D7).
4. Export the table (CSV and text) with secrets redacted per device (ADR-0186).
5. A CLI command for the same thing (CLAUDE.md: every backend feature has a CLI command), `--json` output.
6. Texts in en, cs, de, pl, sk; user documentation in five languages.

**Non-goals**
- Flashing, PIB / UICR, configuration templates (CHESTER batch config is plan 0076; see Risks).
- Opening connections: the run uses the tabs that are already connected; it never connects a device itself.
- Variables, conditions or per-device values in the script (0072 non-goal, kept).
- Remote-support tabs (a customer's device; D5).
- More than 8 devices (the session limit is unchanged).
- Saved CHESTERs (plan 0075) as targets: devices not connected now are out of scope.

## User experience

### Where (D4 open; recommended: a global page "Command on many devices")

Recommended: a global page in the rail, next to Settings, reachable from every tab and with a shortcut, because the
work spans tabs. Alternative: a sub-page of each CHESTER tab's console ("Send to other devices too…"). A global page
amends ADR-0043 (the rail had only Settings as a global page on this branch).

### Page layout (recommended option)

```
Command on many devices
 Devices: [x] CHESTER-M 2159018 (J-Link 1234)   [x] CHESTER 2160011 (Bluetooth)   [ ] CHESTER 2160044 (busy: flashing)
 Command: [ config show                                              ] [Send]   [Load script…]   timeout [2 s ▾]
 ──────────────────────────────────────────────────────────────────────────────────────────────────────────────
 Device                  | State               | Reply                                          | Group | Tab
 CHESTER-M 2159018       | OK                  | app config interval-report 900 …               |  A    | Open ↗
 CHESTER 2160011         | Looks like an error | error: unknown command                         |  B    | Open ↗
 CHESTER 2160044         | Not sent: busy      | —                                              |       | Open ↗
 Summary: 3 devices · 1 OK · 1 looks like an error · 1 not sent · 2 different replies   [Export…] [Copy table]
```

- **Device list.** Every device tab that is connected to a CHESTER console (J-Link RTT `app` target or Bluetooth) is
  listed with a tick, ticked by default. A tab that is Busy, disconnected, running its own batch or an AI command is
  listed but cannot be ticked, with the reason. Other profiles are not listed (D6). No device: "Connect CHESTERs in
  device tabs first (up to 8)." with **New tab**.
- **Input.** One line, Enter sends. A paste of several lines, or **Load script…** (a text file), uses the 0072
  parser and its confirm bar: "Send 12 commands to 3 devices?" [Send] [Cancel] (ADR-0478 rules, D2).
- **Run.** Every ticked device gets the same commands. Recommended (D3): all devices in parallel, each device's
  commands one after another (ADR-0479). A progress chip "Running: 2 of 3 devices done" with **Stop** (cancels at
  once on every device, ADR-0479 D3). During the run each involved tab's console shows "Sent from Command on many
  devices" in its batch chip, and its own Enter and Batch are blocked (as during a batch, 0072 D10; D8).
- **Rows.** State per row:

  | State | Meaning |
  |---|---|
  | Waiting / Running 3 of 12 | queued / in progress |
  | OK | every reply ended, no reply matched an error pattern (ADR-0481; "OK" means only "no error seen") |
  | Looks like an error | at least one reply matched a pattern; the first such command is named |
  | No reply | at least one command ended by timeout with no output (`noOutput`). On CHESTER over RTT, silent setters do this normally, so it is shown neutral, not red |
  | Not sent: <reason> | the tab was busy, disconnected or not CHESTER when the run started |
  | Failed: <error> | the sequence ended with an error (disconnect, send failure): `hwio::Error` message and what to do |
  | Stopped after N of M | the user pressed Stop |

  The reply cell shows the first lines; the row expands to the full kept reply (D9 bounds). For a script the
  reply is the concatenation per command with the command as a header line (D2 layout).
- **Link.** **Open ↗** switches to the device's tab, opens its console and scrolls to the first command's echo (the
  `echoSeq` that 0072 uses for "Show the first", branch `strnad/impl-0072-console-paste`,
  `app/gui/src/viewmodels/console_view_model.h:252`). If the tab was closed, the link is disabled ("Tab closed").
- **Compare (D7, recommended: group identical replies).** Replies are normalised (ANSI stripped, trailing blanks and
  line ends ignored) and grouped; each row shows a group letter and the summary counts the groups. A filter
  "Only rows that differ from the most common reply". Selecting two rows shows a line diff of their replies (D7 b).
- **Export… / Copy table.** CSV (`device,serial,transport,command,state,end,suspected_error,reply`) or text; the
  reply and any secret command argument are redacted per row's profile and target (D11). The file name is
  `many-devices-<date>-<time>.csv`.
- The table lives until the next run or until the app closes; it is not saved. A run continues over page and tab
  switches; closing a tab mid-run ends that row as "Failed: the tab was closed".

### Errors (texts in five languages)

| Case | `hwio::Error` | Message | What to do |
|---|---|---|---|
| No device ticked | `usage.invalid_argument` | "Choose at least one device." | Tick a device |
| Script over the 0072 limits | `usage.invalid_argument` | 0072 texts ("The clipboard…", "The file…") | Split the script |
| Device disconnects during the run | `target.not_connected` (code in `command_sequence.h`, not the plan's `device.not_connected`) | "Stopped after 3 of 12 commands: the device disconnected." | Reconnect it and send the rest to it |
| Send fails | as `ConsoleSession::sendLine` returns | existing batch error text | as today |
| Export cannot be written | `io.write_failed` | "The table could not be saved." | Choose another folder |

## CLI

D10 open; recommended: extend the existing `command` subcommands instead of a new top-level command.

- `hwio chester app command -n SN -n SN … CMD` (J-Link, `-n` repeatable) and `--all` (every enumerated J-Link
  probe that is not used by another process; ≤ 8); `hwio ble command -a ID -a ID … CMD` (BLE, `-a` repeatable).
  Mixing J-Link and BLE in one CLI call is not offered (recommended; alternative: a new `hwio chester many-command`
  taking `jlink:<sn>` / `ble:<id>` device ids as in MCP).
- `--file PATH` and multi-line CMD as in 0072. `--timeout` per command as in 0072.
- Human output: one block per device, `== <device> (<serial>) ==`, then its output in order; at the end a summary
  "3 devices: 1 OK, 1 looks like an error, 1 failed; 2 different replies". Devices run in parallel; output is
  printed per device when that device is done (never interleaved).
- `--json`: `{"devices": [{"device": "jlink:1234", "serial": "...", "state": "ok|suspected_error|no_reply|failed|stopped",
  "error": {...}|null, "group": 0, "commands": [{"command", "end", "suspected_error", "lines": [...]}]}]}`.
- Secrets: stdout is the user's own terminal and is not redacted (same as `command` today); `--redact` (D11) applies
  the console-file redaction.
- Exit code (D10): 0 when every device ran every command (suspected errors included, as ADR-0480); a new code for
  "some devices failed" only if the user wants it (recommended: 1 when at least one device failed or was not sent,
  with the existing error code of the first failure in `--json`).
- With one device the output and exit code are exactly as today.

## Design

### Backend (`libs/device`)

New `hwio/device/multi_command.h` (owner thread, like `CommandSequence`):

```cpp
struct MultiTarget {                    // one row
    QPointer<ConsoleSession> session;   // not owned; the GUI tab or the CLI owns it
    std::string label;                  // "CHESTER-M 2159018" (from DeviceInfo / probe / address)
    std::string serial;                 // DeviceInfo::deviceSerial(), "" = unknown
    std::string profileId, targetId;    // redaction and error patterns
    std::optional<CaptureHooks> hooks;  // none for local tabs (D5)
};
enum class RowState : std::uint8_t { Waiting, Running, Ok, SuspectedError, NoReply, NotSent, Failed, Stopped };
struct RowReply {                       // kept per row, bounded (D9)
    std::vector<SequenceStep> steps;
    std::vector<ConsoleLine> lines;     // kept as lines (with Direction) so redaction works on export
    bool clipped = false;
};
class MultiCommand : public QObject {
    Q_OBJECT
public:
    [[nodiscard]] static Result<std::unique_ptr<MultiCommand>>
    start(std::vector<MultiTarget> targets, std::vector<std::string> commands, MultiOptions options);
    void stop();                                   // stops every sequence at once
    [[nodiscard]] std::span<const RowState> states() const noexcept;
    [[nodiscard]] const RowReply& reply(std::size_t row) const;
    [[nodiscard]] std::vector<int> groups() const;  // D7: group index per row, -1 = no reply
signals:
    void rowChanged(std::size_t row);
    void finished();
};
// D11: one row's lines as written to a file.
[[nodiscard]] std::vector<std::string> redactedReply(const MultiTarget& target, const RowReply& reply);
```

- One `CommandSequence` per target, all started together (D3 recommended: parallel). They run on the GUI / CLI
  owner thread, as every `ConsoleSession` facade does; the vendor calls stay on each session's worker (J-Link session
  thread, shared BLE thread), so no new threads and no shared mutable state.
- **Eligibility** is checked by the caller (GUI ViewModel, CLI) and passed in as `NotSent` rows with a reason; the
  backend refuses a target whose session is not Connected (`target.not_connected`) as `CommandSequence::start` does.
- **Error patterns** per row from `shellErrorPatternsOf(session)` (0072 branch). **NoReply** comes from
  `CaptureEnd::Timeout` with no output after the echo (`CaptureResult::noOutput`, `command_capture.h:88-91`);
  `SequenceStep` would need that flag added (a small change to the 0072 code; checklist S1).
- **Grouping (D7):** normalise each row's Out lines (ANSI stripped, trailing blanks trimmed), hash the joined text,
  group equal hashes; group 0 = the most common reply. Pure function, unit-tested.
- **Bounds (D9):** rows ≤ `SessionRegistry::maxSessions` (8); commands ≤ `maxCommandCount` (10 000, 0072);
  kept reply per row ≤ 64 KiB and ≤ 1000 lines (recommended; the rest is in the tab's console log and file,
  which keep everything by their own bounds), `clipped` set beyond that. Worst case 8 × 64 KiB = 512 KiB.
- **Timeout (D8):** per command, default 2 s (0072 D8), choice 2 / 5 / 10 / 30 s on the page, `--timeout` in the CLI.

### GUI (`app/gui`)

- `MultiCommandViewModel` (global page view model if D4 is "global"; Qt parent = `AppViewModel`). It reads the tab
  list (`DeviceTabListModel`), builds `MultiTarget`s from connected CHESTER tabs, owns the `MultiCommand` run
  (`std::unique_ptr`), exposes a `QAbstractListModel` of rows (≤ 8) and the summary, `send(text)`, `loadScript(url)`,
  `stop()`, `exportTable(url, format)`, `copyTable()`, `openTab(row)`.
- Each involved tab's `ConsoleViewModel` gets "external batch" state (chip text, Enter and Batch blocked, D8) so the
  user's own typing cannot interleave with the run. The tab's `busy` state is not used (that would pause pages).
- `DeviceTabViewModel` exposes the device serial (from `DeviceInfo::deviceSerial`) for the row label.
- QML: `MultiCommandPage.qml` from existing H* components; no logic in QML (ADR-0003). Clipboard and paste as 0072
  (`app/gui` C++ only, ADR-0004).
- Shown in the user modes chosen in D12 (recommended: Advanced and Expert).

### CLI (`app/cli`)

- `-n` / `-a` become repeatable; each device opens its own session (as `CliDeviceProvider` does, ≤ 8). The
  sequences run in the existing event loop through `MultiCommand`; the single-device path is unchanged.

### MCP (D10 b)

Recommended: **no new tool**. An AI client already calls `send_command` per device (`list_devices` lists them) and
can compare the results itself; 0072 D7 ("send_command takes no list") stays. Alternative: a tool
`send_command_many` (devices[], command) returning rows; it would need a consent category, because there is no
read-only allowlist and the same setter on 8 devices is a bigger change than on one.

## Decisions requiring user confirmation

| # | Question | Options | Decision (by user) | ADR |
|---|---|---|---|---|
| D1 | Scope and scale | — | **Several CHESTERs connected at once (J-Link and/or BLE); one command or script to all; compare replies. Up to 8 (session limit), one input line, one table, a row per device with reply and OK / error state, a link to its tab. For support and customers; production flashing dropped.** (user, 2026-12-11) | at approval |
| D2 | Script | single command only / several lines with the 0072 parser, confirm bar and pacing | Recommended: **several lines, 0072 rules unchanged** (the user said "command or script"); the reply cell shows each command as a header line | open |
| D3 | Run order across devices | all devices in parallel / one device after another | Recommended: **parallel** (8 × timeout would be slow; each session has its own worker) | open |
| D4 | Where the page lives | global page in the rail (amends ADR-0043) / sub-page of a tab's console / a tab's Tools page | Recommended: **global page** next to Settings | open |
| D5 | Which tabs take part | connected CHESTER tabs only / also remote-support tabs (customer devices) | Recommended: **local tabs only**; a customer's device needs per-command visibility (plan 0062) | open |
| D6 | Profiles | CHESTER only (`chester` profile, `app` target, BLE) / any device with a shell | Recommended: **CHESTER only** for now; generic later via the profile's patterns | open |
| D7 | Compare view | (a) group identical replies + "only rows that differ" filter; (b) plus a line diff of two chosen rows; (c) a full matrix diff | Recommended: **(a) + (b)** | open |
| D8 | Tab console during a run; timeout | block Enter / Batch on involved tabs vs allow (interleaves); timeout fixed 2 s vs choice 2/5/10/30 s | Recommended: **block**, and **a timeout choice** (2 s cuts slow replies such as `lte` commands and creates false differences) | open |
| D9 | Bounds | kept reply per row 64 KiB / 1000 lines / other | Recommended: **64 KiB and 1000 lines per row**, rest only in the tab's log | open |
| D10 | CLI and MCP shape | CLI: repeatable `-n` / `-a` + `--all` (no mixing) vs a new `hwio chester many-command` with `jlink:` / `ble:` ids; exit code 1 when a device failed vs 0; MCP: no new tool vs `send_command_many` with consent | Recommended: **repeatable options + `--all`, exit 1 on a failed device, no MCP tool** (amends ADR-0480 only for several devices) | open |
| D11 | Secrets | export always redacted; screen and Copy unredacted (as the console) vs Copy redacted too; CLI `--redact` option vs always redacted | Recommended: **export redacted always; screen unredacted; Copy redacted; CLI unredacted by default with `--redact`** | open |
| D12 | User modes | every mode / Advanced and Expert / Expert only | Recommended: **Advanced and Expert** (amends plan 0045's table by a new ADR) | open |

## Implementation steps

- [ ] S0 Plan 0072 merged into the target branch (`CommandSequence`, `parseCommandText`, `shellErrorPatterns`).
- [ ] S1 `SequenceStep::noOutput` (from `CaptureResult::noOutput`) in `CommandSequence`; unit test.
- [ ] S2 `MultiCommand` in `libs/device`: start, parallel sequences, row states, stop, tab / session gone, bounds,
  grouping, `redactedReply`; unit tests with the fake console sessions (J-Link and BLE fakes).
- [ ] S3 CLI: repeatable `-n` / `-a`, `--all`, per-device human blocks, `--json` rows, exit code (D10),
  `--redact` (D11); end-to-end tests with the fake J-Link (two probes in one scenario) and the fake BLE.
- [ ] S4 GUI: `MultiCommandViewModel`, row model, page registration (D4), the console's external-batch state (D8),
  the device serial on the tab, `openTab(row)` with scroll to `echoSeq`; ViewModel unit tests.
- [ ] S5 QML page, paste / Load script with the 0072 confirm bar, export and copy; Qt Quick tests; `all_qmllint`.
- [ ] S6 Translations (`update_translations`, five languages, 0 unfinished; `i18n/GLOSSARY.md` term for the page
  name) and user documentation in five languages; release note.
- [ ] S7 New ADRs for the confirmed decisions; amendment ADRs for ADR-0043 / plan 0045 / ADR-0480 as needed.
- [ ] S8 Verification (below).

## Tests and verification

- Unit (GoogleTest): `MultiCommand` with 1, 2 and 8 fake sessions; parallel progress; one device disconnecting mid
  run (others continue); Stop; a tab closed (QPointer gone); suspected error and NoReply classification; bounds
  (clipped at 64 KiB / 1000 lines); grouping (ANSI, trailing blanks, identical vs different); redaction of a
  `lrw config appkey …` command and an `info show` claim token in the export.
- CLI end-to-end: two fake J-Link probes, `-n A -n B "config show"` human and `--json`, `--file`, exit codes;
  BLE `-a X -a Y` with the fake BLE scenario; one device = output identical to today.
- GUI: ViewModel tests (eligibility reasons, blocked console input during a run, open tab link); Qt Quick test of
  the page; clang-tidy zero findings; ASan + UBSan and TSan runs of the new tests.
- Manual: three real CHESTERs (two J-Links + one Bluetooth) on Linux and Windows: `config show`, a 10-line script
  pasted from Excel, a device unplugged mid run, export opened in a spreadsheet with no secret visible.
- HIL (`HWIO_HIL=1`): two CHESTERs, `version` on both, both rows OK and in one group.

## Risks and open points

- **Depends on 0072**, which is In progress on its own branch; any change there (for example the `noOutput` flag)
  must be agreed in that plan or here.
- **False differences.** Replies with per-device values (serial, uptime, RSSI) never group; the "only differs"
  filter is most useful for `config show`-like output. A future option could ignore given lines.
- **Load.** 8 parallel RTT polls plus BLE notifications on the GUI thread; the console facades already handle one
  tab each, but the combined line rate during `config show` on 8 devices should be checked (manual test).
- **Boundary with plan 0076 (CHESTER batch config).** 0076 may also send configuration to several CHESTERs. To be
  agreed at approval: whether 0076 uses `MultiCommand` as its engine, or this page stays plain commands only.
- The session limit 8 is unchanged; with 8 CHESTERs there is no room for another tab.
- The serial number is known only after `info show` has run on the tab; until then the row shows the J-Link serial
  or Bluetooth address.
