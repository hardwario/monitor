# 0079 — NFC reader capability check

- **Status:** Approved (2026-12-11, Matej Strnad: "Approve, release 2.1"; D-U1, D-U2 and D1–D12 as answered on 2026-12-11)
- **Milestone:** release **2.1** (user, 2026-12-11)
- **Author:** Claude, for Matej Strnad, 2026-12-11 (interview of 2026-12-11)
- **Related ADRs:** ADR-0341 (PC/SC adapter, quirk table), ADR-0412 (field recovery per reader), ADR-0413
  (firmware that does not answer), ADR-0346 (CLI `hwio nfc` / `hwio sticker`), ADR-0347 (MCP read-only STICKER tools),
  ADR-0348 (GUI NFC transport), ADR-0025 (settings), ADR-0007, ADR-0027. New: ADR-0509 (known list + first tag, amends ADR-0341)
  and ADR-0510 (GUI / CLI, ACR1581 Supported at once, touches N-5 of the 0041 addition 2026-11-24), Accepted 2026-12-11.
- **Depends on:** plans 0041 (In progress) and 0042 (In progress), as on branch `strnad/sticker-support-c12656`
  (tip `e23946fa`, which contains `strnad/impl-0041-sticker-nfc-281818` and `strnad/impl-0068-stickerdb`). 0043
  (branch `strnad/impl-0043-sticker-tools`) is not needed. None of this code is on `main` or on this branch.

All `file:line` references below are to branch `strnad/sticker-support-c12656` at `e23946fa`.

## Context

The user's idea (2026-12-11): *"verify NFC reader if they have support for requested protocols"*.

STICKER talks raw ISO 15693 frames through the PC/SC 2.02 Part 3 **transparent exchange** (ADR-0341). Many PC/SC
contactless readers do not offer that exchange, or not for ISO 15693. Today the user finds out only when a STICKER is
placed and the read fails:

- `Iso15693Link::startSession()` (`libs/hw/pcsc/src/iso15693_link.cpp:160-183`) sends "start session" and "switch
  protocol to ISO 15693"; any `nfc.reader_failed` from either becomes `nfc.reader_unsupported`.
- `transparent()` (`iso15693_link.cpp:214-247`) maps every non-`90 00` status word, a short response, a `C0` status
  object that is not success and a truncated data object to `nfc.reader_failed`. So today "unsupported" also covers
  a garbled or truncated reply at session start, not only a refused function.
- The error text names one reader: "Use an ACS ACR1552 or another reader with PC/SC transparent ISO 15693 support."
  (`libs/core/src/error.cpp:1537-1547`).
- The reader table `ReaderQuirks` (`libs/hw/pcsc/include/hwio/hw/pcsc/reader_quirks.h:16-22`,
  `src/reader_quirks.cpp:19-30`) is keyed by **reader-name prefix** and has two entries: `ACS ACR1552`
  (`verified = true`, RF off/on) and `ACS ACR1581` (`verified = false`, ask the user). `verified` means "a HIL run
  passed on this reader" (decision N-5), not "the protocol works". Unknown readers get `verified = false`
  (`reader_quirks.cpp:47-51`).
- `hwio nfc readers` (`app/cli/src/nfc_commands.cpp:87-121`) prints READER, TAG, in use, QUIRKS (`standard` or
  `standard (untested)`) and FIELD RECOVERY; `--json` has `name, tagPresent, inUse, atr, quirks, verified,
  fieldRecovery`.
- The GUI reader list (0042, `app/gui/src/viewmodels/nfc_reader_list_model.h:38-50`,
  `app/gui/qml/shell/NfcReaderList.qml:170-171`) shows name and "Tag present" / "No tag" / "In use (tab N)". It hides
  a combined reader's SAM slot; the CLI lists it (`app/cli/src/nfc_support.cpp:53`).
- The MCP tool `nfc_list_readers` (`libs/mcp_tools/src/tools/sticker_tools.cpp:408`) lists readers too.

What identifies a reader today: **only its PC/SC name**. `ReaderInfo::atr` (`types.h:47`) is the ATR of the *tag* on
the reader (`reader_monitor.cpp:34-44`), not of the reader. `IPcscApi` (`pcsc_api.h:106-134`) has no
`SCardGetAttrib`, and no vendor escape or GET DATA for the reader model is sent anywhere. Names seen on Linux
(pcsc-lite 2.4.1): `ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] (RR673-000211) 00 00` and
`ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader PICC] 00 00` (0041 feasibility record and addition). The
Windows and macOS formats of the same readers are **not recorded** anywhere in the repository (risk R1).

PC/SC cannot tell, without a tag, whether a reader supports the transparent ISO 15693 exchange: the start-session
APDU goes to a card handle, and a card handle needs a card in the field. Hence the user's answer: a known list plus a
test on the first tag, remembered per reader model.

## Goals / Non-goals

**Goals**
1. As soon as a reader appears, the reader list (GUI) and `hwio nfc readers` (CLI, MCP) show its support state for
   STICKER: **Supported**, **Not supported: why**, or **Not verified yet** — before any STICKER is placed.
2. Readers on a reviewed built-in list are Supported (or Not supported) at once.
3. An unknown reader is tested on the first tag placed on it, as part of the normal first session; the result is
   remembered for that reader **model** (not that one unit), in both GUI and CLI.
4. A wrongly remembered result can be cleared (re-test).
5. Texts in en, cs, de, pl, sk; CLI English.

**Non-goals**
- A separate "readers" section in Doctor or the setup wizard (not chosen by the user, 2026-12-11). The existing
  Doctor NFC checks (`pcsc-service`, `nfc-reader-access`) stay as they are.
- Checking other protocols (ISO 14443, NFC-A/B, FeliCa) for future devices (not chosen; the support state is shaped
  so that a second protocol could be added later, see D10).
- Testing a reader without a tag (impossible over PC/SC in general; see Context).
- Vendor-specific escapes (`SCardControl`) to read the reader model or firmware.
- Changing field recovery (ADR-0412); this plan only reports it as it is.

## User experience

### GUI: NFC view of "Choose device" (0042)

Each reader row gets a second line with the support state (texts decided 2026-12-11, D7):

| State | Row text | Look |
|---|---|---|
| Known supported | "Supported" | normal |
| Tested supported | "Supported (tested on this computer)" | normal |
| Known unsupported | "Not supported: this reader cannot send ISO 15693 commands." | warning colour, icon |
| Tested unsupported | "Not supported: the reader refused the ISO 15693 session (tested DATE)." | warning colour, icon |
| Unknown | "Not verified yet: place a STICKER to test it." | muted |

The existing "Tag present" / "No tag" / "In use (tab N)" stays on the row. A reader that is **Not supported**
(D6, decided 2026-12-11):
- stays in the list and can be selected, but is never preselected when another reader is usable;
- when a STICKER is placed on it, Monitor does not start a session; the status line shows the
  `nfc.reader_unsupported` panel with the reason and an action **Test again** (forgets the remembered result of a
  *tested* reader and reads the STICKER now). Known-unsupported readers have no Test again (D6).

When the first tag on an unknown reader settles the question, the row updates in place (`setRows` keeps focus,
`nfc_reader_list_model.h:60-61`). No dialog.

SAM slots stay hidden in the GUI.

### Error text

`nfc.reader_unsupported` (D8, decided 2026-12-11):
- message (unchanged): "This NFC reader cannot talk to STICKER."
- cause: from the remembered or known reason, e.g. "The reader refused the ISO 15693 transparent session." /
  "This reader model does not support ISO 15693."
- suggestion: "Use a reader listed as supported in the documentation, for example the ACS ACR1552." + link to
  `docs/<lang>/sticker-nfc.md#readers`.

## CLI

`hwio nfc readers` gains a **SUPPORT** column; QUIRKS and FIELD RECOVERY stay (D9):

```
$ hwio nfc readers
READER                                                            TAG           SUPPORT               QUIRKS               FIELD RECOVERY
ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] (RR6..) 00 00  tag present   supported             standard             rf-off-on
ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader SAM] 00 00       —             not supported (SAM)   standard (untested)  ask-user
Generic Smart Card Reader 00 00                                     —             not verified yet      standard (untested)  ask-user
```

`--json`: each row gains (existing keys unchanged, `verified` keeps its HIL meaning):

```json
"support": {
  "state": "supported" | "unsupported" | "unknown",
  "source": "known" | "tested" | "none",
  "reason": "session-refused" | "protocol-refused" | "known-unsupported" | "sam-slot" | null,
  "testedAt": "2026-12-11T10:22:03Z" | null,
  "modelKey": "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC]"
}
```

New options / commands (D5 and D9, decided 2026-12-11):
- `hwio nfc readers` never tests by itself (it is a one-shot listing). Any `hwio sticker …` command and
  `hwio nfc console` record the outcome of their first session on an unknown reader, like the GUI.
- `hwio nfc readers --test [--reader NAME]`: if a tag is on the reader, run the test now (exclusive connect, session,
  ISO 15693 switch, one read-only frame, end) and print the result; no tag → `nfc.no_tag` after `--wait`.
- `hwio nfc readers --forget [--reader NAME | --all]`: clear remembered results (re-test on the next tag).

Exit codes unchanged (ADR-0024). MCP `nfc_list_readers` returns the same `support` object; MCP gets no `--test` or
`--forget` (read-only, ADR-0347).

## Design

### Support state (pure, `libs/hw/pcsc`)

```cpp
namespace hwio::hw::pcsc {
enum class SupportState : std::uint8_t { Supported, Unsupported, Unknown };
enum class SupportSource : std::uint8_t { Known, Tested, None };
enum class UnsupportedReason : std::uint8_t { None, SessionRefused, ProtocolRefused, KnownUnsupported, SamSlot };

struct ReaderSupport {
    SupportState state = SupportState::Unknown;
    SupportSource source = SupportSource::None;
    UnsupportedReason reason = UnsupportedReason::None;
    std::optional<std::chrono::sys_seconds> testedAt;
};

// "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] (RR673-000211) 00 00"
//   -> "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC]"   (D2)
[[nodiscard]] std::string readerModelKey(std::string_view readerName);

// The verdict of the first session on a reader, or nullopt when it proves nothing (see table).
[[nodiscard]] std::optional<ReaderSupport> classifyFirstSession(const FirstSessionOutcome& outcome);
}
```

`ReaderQuirks` (`reader_quirks.h:16-22`) gains `SupportState support` and `UnsupportedReason reason`, separate from
`verified` (D4). Entries: ACR1552 Supported; ACR1581 per D4. Known-unsupported entries only after review (D3).

### Model key (D2 a, decided 2026-12-11)

Normalise the PC/SC name: drop a trailing `" NN NN"` (pcsc-lite reader and slot index), a trailing `" (SERIAL)"`
(pcsc-lite unit serial), and on Windows a trailing `" N"` index. Keep the bracketed slot name (`[... PICC]` /
`[... SAM]`) so the two slots of a combined reader are different models. The function is pure and table-tested with
the recorded Linux names; Windows and macOS names are added to the tests from the bench (step 9) before release.
Known-list lookup stays the existing longest-prefix match on the full name (`reader_quirks.cpp:36-52`).

### What "test on the first tag" means precisely (D1 b, decided 2026-12-11)

It is **not a separate probe**: the outcome of the normal first `Iso15693Link::open()` plus the first transceive on
an unknown reader, on that reader's `ReaderWorker` thread (one owner per reader, ADR-0341). A separate probe would race
the STICKER read for the exclusive card (`SCARD_SHARE_EXCLUSIVE`). `Iso15693Link` records a `FirstSessionOutcome`
(start-session result + status word, switch result + status word, first transceive result, the tag's ATR).

| Outcome | Precondition | Verdict | Remembered |
|---|---|---|---|
| start session answers `C0` status error or SW `6A 81` / `6D 00` / `6E 00` / `68 xx` (function or class not supported) | — | Unsupported, `SessionRefused` | yes |
| session OK, switch to ISO 15693 refused the same way | tag ATR is a PC/SC Part 3 ATR with standard byte `0x0B` (ISO 15693; `3B 8F 80 01 80 4F 0C A0 00 00 03 06 0B …`, feasibility record) | Unsupported, `ProtocolRefused` | yes |
| session OK, switch refused | tag ATR is another standard or not Part 3 | none (a non-ISO 15693 card, e.g. a bank card) | no |
| session + switch OK, first transceive returns a tag response object `97` | — | Supported | yes |
| session + switch OK, transceive gives no tag response / tag lost | — | none | no |
| short or truncated response, `nfc.reader_in_use`, `nfc.tag_lost`, `cancelled`, timeout, any other PC/SC error | — | none | no |

Consequence for current behaviour: `startSession()` keeps returning `nfc.reader_unsupported` as today for the user's
operation, but only the rows marked "remembered" write a verdict. A remembered **Supported** never blocks anything;
a remembered **Unsupported** makes the GUI skip the session (D6).

The explicit `hwio nfc readers --test` uses the same sequence and classification; its read-only frame is ISO 15693
Get System Info (`02 2B`), which every Type 5 tag answers (D1 alternative a uses only session + switch).

### Where the result is stored (D11 a, decided 2026-12-11: `hwio::Settings`)

`hwio::Settings` (`libs/core/include/hwio/core/settings.h:3-12`) is the INI file already shared by GUI and CLI, with
file locking between processes. It supports only bool, int, string and path values, so the list is one JSON string
under `nfc/testedReaders`:

```json
{"v":1,"readers":[{"model":"Generic Smart Card Reader","state":"unsupported","reason":"session-refused","at":"2026-12-11T10:22:03Z","monitor":"2.1.0"}]}
```

Bounded to **32 models** (`hw::pcsc::maxReaders`, `types.h:18`); when full the entry tested longest ago is dropped.
A malformed value is ignored with a logged warning and rewritten on the next verdict. Schema: the next free
`currentSettingsSchema` (3 on this branch, `settings.h:36`; 0068 or others may bump it first) with a no-op migration.
The 0068 SQLite database (branch `strnad/impl-0068-stickerdb`) was considered: it is about STICKERs and their keys,
lives behind the keychain, and would make reader support depend on 0068. Settings has neither cost.

Owner: `hwio::device::NfcReaderSupportStore` (new, `libs/device`), used on the thread that owns its `Settings`
object. In the GUI that is `NfcService` on the GUI thread; the worker posts the verdict there by a queued call
(`ReaderWorker` never touches `Settings`). In the CLI it is the command's thread after the session.

```cpp
namespace hwio::device {
class NfcReaderSupportStore {
public:
    explicit NfcReaderSupportStore(Settings& settings);        // Settings outlives the store
    [[nodiscard]] hw::pcsc::ReaderSupport supportFor(std::string_view readerName) const; // SAM, known list, remembered, else Unknown
    [[nodiscard]] Result<void> remember(std::string_view readerName, const hw::pcsc::ReaderSupport& verdict);
    [[nodiscard]] Result<void> forget(std::string_view readerName);
    [[nodiscard]] Result<void> forgetAll();
};
}
```

Precedence in `supportFor`: SAM slot (`isSamSlot`, Unsupported `SamSlot`) → known list → remembered → Unknown. A
remembered result never overrides the known list (D3).

### Threading and data flow

```
ReaderMonitor (jthread) --snapshot--> NfcService (GUI thread) --supportFor()--> NfcReaderListModel rows
ReaderWorker (jthread)  first session outcome --queued--> NfcService::onFirstSession --remember()--> Settings
                                                                    \--> rows refreshed
```

`ReaderMonitor` stays unchanged (it does not know about settings). The CLI path is single-threaded after the worker
joins.

### Errors

| Code | When | Text change |
|---|---|---|
| `nfc.reader_unsupported` | session refused (as today), or GUI skipped the session on a remembered/known Unsupported reader | cause from the reason, suggestion per D8 |
| `nfc.no_tag` | `--test` without a tag | unchanged |
| `settings.*` (existing) | the verdict could not be written | logged; the verdict still shows for this run |

No new error code is recommended. Every new text goes through `update_translations` and is translated into cs, de,
pl, sk (glossary: "supported", "not verified").

## Decisions requiring user confirmation

| # | Question | Options | Decision (by user) | ADR |
|---|---|---|---|---|
| D-U1 | When is support shown | As soon as a reader appears: "Supported" / "Not supported: why" / not yet known in the reader list, before any STICKER is placed | user, 2026-12-11 | ADR-0509 |
| D-U2 | How support is learned | Known list + test on the first tag: listed models are Supported at once; an unknown reader shows "Not verified yet", is tested on the first tag, and the result is remembered for that reader model | user, 2026-12-11 | ADR-0509 |
| D1 | What the first-tag test is | a) session start + ISO 15693 switch only; b) a) + one successful transceive for Supported, negatives only from refused session/switch with an ISO 15693 ATR (table above) | **b)** — decided (user, 2026-12-11) | ADR-0509 |
| D2 | Key of "reader model" | a) normalised PC/SC name (drop index and serial, keep slot); b) USB VID:PID via a new `SCardGetAttrib` (needs a card or direct connect; direct was refused on the ACR1581); c) full name | **a)** — decided (user, 2026-12-11) | ADR-0509 |
| D3 | Who maintains the known list | a) extend the built-in reviewed `ReaderQuirks` table (code + tests); b) a JSON data file shipped as a resource; c) a) + a user-editable file | **a)**, only entries verified on hardware; known-unsupported entries (e.g. readers without ISO 15693) added only after a bench check — decided (user, 2026-12-11) | ADR-0509 |
| D4 | ACR1581: Supported at once? (touches N-5) | a) yes: its exchange was verified on 2026-11-23; `verified` (HIL) stays false and "untested" stays in QUIRKS; b) no, "Not verified yet" until the 0041 step 17 HIL run | **a)**; N-5 keeps governing the docs reader list and `verified` — decided (user, 2026-12-11) | ADR-0510 |
| D5 | Does `hwio nfc readers` test | a) never; b) `--test` option runs the test on a present tag; c) always when a tag is present | **b)** — decided (user, 2026-12-11) | ADR-0510 |
| D6 | A reader that is Not supported | a) hidden; b) listed, greyed, not selectable; c) listed with warning, selectable, never preselected, no session started, error with "Test again" (tested only) | **c)** — decided (user, 2026-12-11) | ADR-0510 |
| D7 | Wording of the states | texts in the UX table | as proposed — decided (user, 2026-12-11) | ADR-0510 |
| D8 | `nfc.reader_unsupported` texts | a) unchanged; b) cause from the reason, suggestion points to the docs reader list | **b)** — decided (user, 2026-12-11) | ADR-0510 |
| D9 | CLI shape | SUPPORT column + `support` JSON object; `--test`, `--forget [--all]` on `hwio nfc readers` vs a new `hwio nfc reader-support` subcommand | options on `readers` — decided (user, 2026-12-11) | ADR-0510 |
| D10 | Prepare for other protocols | a) support state for "STICKER (ISO 15693)" only; b) a map protocol → state | **a)** (non-goal), JSON leaves room: `support` can become per-protocol later — decided (user, 2026-12-11) | ADR-0509 |
| D11 | Where the remembered result lives | a) `hwio::Settings` (one JSON string, ≤ 32 models); b) the 0068 SQLite database; c) its own JSON file in the app data dir | **a)** — decided (user, 2026-12-11) | ADR-0509 |
| D12 | Re-test after a Monitor update | a) remembered forever until `--forget` / Test again; b) Unsupported results re-tested once after a Monitor version change | **b)** (a fixed classification bug should not stay remembered) — decided (user, 2026-12-11) | ADR-0509 |

## Implementation steps

- [ ] 1. `libs/hw/pcsc`: `SupportState`, `SupportSource`, `UnsupportedReason`, texts; `readerModelKey()`;
      `ReaderQuirks.support` / `.reason`; table entries per D3/D4. Unit tests (names from Linux; Windows/macOS from
      step 9).
- [ ] 2. `Iso15693Link`: record `FirstSessionOutcome` (status words of start/switch, first transceive, tag ATR);
      `classifyFirstSession()` with the table above; ATR parser for the PC/SC Part 3 standard byte. Unit tests with
      the GMock `IPcscApi` for every row.
- [ ] 3. Fake PC/SC: scenario keys for switch refusal, non-ISO 15693 ATR, transceive without response; scenarios
      `unknown_reader_supported.json`, `unknown_reader_protocol_refused.json`, `bank_card_on_unknown_reader.json`
      (existing `unsupported_reader.json` stays).
- [ ] 4. `libs/device`: `NfcReaderSupportStore` (JSON in `nfc/testedReaders`, bound 32, malformed value tolerated);
      settings schema bump with no-op migration; D12 version check. Unit tests with `Settings::openFile`.
- [ ] 5. `ReaderWorker` / `StickerSession`: hand the first-session outcome of an unknown reader to the owner (queued in
      the GUI, direct in the CLI); skip the session on a known/remembered Unsupported reader (GUI, D6).
- [ ] 6. CLI: SUPPORT column, `support` JSON, `--test`, `--forget [--all]`; `hwio sticker …` and `hwio nfc console`
      remember verdicts. MCP `nfc_list_readers` adds `support`. E2E tests with the fake scenarios.
- [ ] 7. GUI: `NfcReaderListModel` roles `SupportStateRole`, `SupportTextRole`; `NfcPickerViewModel` preselect skips
      Unsupported, "Test again" action; `NfcReaderList.qml` second line. Qt Quick tests.
- [ ] 8. Error texts (D8), `update_translations`, cs/de/pl/sk, glossary; docs `docs/<lang>/sticker-nfc.md` "Readers"
      section (known list, what "Not verified yet" means, how to re-test) in five languages.
- [ ] 9. Bench: record the PC/SC names of the ACR1552 and ACR1581 on Windows 11 and macOS; add them to the
      `readerModelKey` tests; run an unknown-reader first-tag test if a non-listed reader is at hand.

## Tests and verification

- Unit: `readerModelKey` (Linux names with serial and index, combined reader PICC/SAM, Windows/macOS names from
  step 9); `classifyFirstSession` every table row, incl. "bank card on unknown reader → no verdict" and "truncated
  reply → no verdict"; store bound (33rd model drops the oldest), malformed JSON, two processes writing (last writer
  wins, no corruption).
- CLI e2e (fake): unknown reader shows "not verified yet"; after `hwio sticker basic-info` it shows "supported" in a
  new process; protocol-refused scenario shows "not supported" with reason; `--forget` returns it to unknown;
  `--test` without a tag → `nfc.no_tag`; `--json` schema.
- GUI (Qt Quick Test + fake): row texts for all five states; Unsupported reader not preselected; placing a STICKER on
  it shows the error with Test again; Test again on a tested reader runs a session.
- ASan+UBSan and TSan (verdict crossing from the worker to the GUI thread), clang-tidy zero findings, clang-format,
  `check_translations` 0 unfinished.
- HIL (`HWIO_HIL=1`, ACR1552 / ACR1581 + STICKER): `hwio nfc readers` shows Supported at once on both (per D4).
- Manual: Windows 11 and macOS — names normalise to the same model key across re-plug and USB port change.

## Risks and open points

- **R1 — Windows/macOS reader names are unrecorded.** The normalisation rule for them is a guess until step 9. A
  wrong rule only costs a re-test per unit (it never makes a reader Supported wrongly), but must be fixed before
  release.
- **R2 — A wrong remembered "Not supported"** would lock the user out of a working reader. Mitigations: negatives only
  from refused functions with an ISO 15693 tag present; Test again / `--forget`; re-test after a Monitor update (D12).
- **R3 — Readers that pass session + switch but misbehave later** (the ACR1581 RF off/on defect, ADR-0412) show as
  Supported: "Supported" means "can talk ISO 15693", not "fully tested". The QUIRKS "(untested)" and field-recovery
  columns stay to tell the difference; the GUI does not show them (decided 2026-12-11, ADR-0510: docs only).
- **R4 — Same model, different firmware** may differ in support; the model key cannot see firmware. Accepted; Test
  again covers it.
- **R5 — Classification depends on status words** (`6A 81`, `6D 00`, …) that are reader-specific; a reader that
  answers "unsupported" with an unusual code yields "no verdict" and stays Not verified yet (safe side).
- The support state is not shown in the device bar of a STICKER tab (decided 2026-12-11, ADR-0510).
