# 0069 — Tester feedback on 2.0.0-rc.6 (Freelo, app-monitor, 2026-12-07)

- **Status:** In progress (implementation done 2026-12-08; hardware checks H1–H5 pending). Approved 2026-12-08,
  Matej Strnad: "Approve plan 0069"
- **Milestone:** 2.0.0-rc.7
- **Author:** Claude (triage), for Matej Strnad, 2026-12-08
- **Related ADRs:** ADR-0471 (own BlueZ pairing agent on Linux), ADR-0472 (QtDBus in `libs/hw/ble` on Linux),
  ADR-0473 (CHESTER-Z entry in the STM32 chip list). Existing: ADR-0004, ADR-0076, ADR-0084, ADR-0186, ADR-0227,
  ADR-0250, ADR-0353, ADR-0380, ADR-0424, ADR-0425, ADR-0428.
- **Depends on:** plan 0057 (generic Nordic device, branch `strnad/impl-0057-generic-nordic`) merged into main
  (decision U4); plan 0060 phase B (B1, B2, B6) is implemented in the same release.

## Context

Freelo project `app-monitor`, task list "Testing". On 2026-12-07 the tester retested 2.0.0-rc.6 on Ubuntu 26.04
(GNOME on Wayland, BlueZ 5.85, J-Link Software 9.82, J-Link EDU Mini, CHESTER-M R3.4) and attached the report
"HARDWARIO Monitor 2.0.0-rc.6 - Test report (Ubuntu).pdf" (task "Testovací report verze uložený v docs/tests/").
16 items passed, all November findings except plan 0060 B1/B2 are verified fixed. Open findings:

| ID | Finding (report section 3) | Freelo task | Item here |
|---|---|---|---|
| F1 | First Bluetooth pairing on GNOME: no passkey window and no "Pair" step; CHESTER logs `Pairing failed (reason: 4)` (SMP Confirm Value Failed: no passkey was entered) at each attempt and drops the link; after ~10 attempts in 30 s the app says "The signal is weak or the device is busy with another connection." With an external pairing agent everything works. | Testy BLE | F1 |
| F2 | LoRaWAN module guide, step "Connect the J-Link to the LoRaWAN connector": an empty frame instead of a drawing | Flash LRW (STM32L072) a CHESTER-Z (STM32L010) | F2 |
| F3 | CHESTER-Z (STM32L010) is not in the chip list ("Not for STM32L010") | same | F3 |
| F4 | Flashing over Bluetooth not available | Testy BLE | **not in 2.0** (U6) |
| F5 | Diagnostics, J-Link list: the firmware text is empty while the app's own tab uses the probe ("firmware (unknown)"); `hwio jlink info` shows "J-Link EDU Mini V1 compiled Sep 23 2026" | Testy J-Link | F5 |
| — | A command sent within ~0.5 s after a reset gets no answer (10 of 10) — accepted by the tester | Testy J-Link | plan 0060 B2 |

## Triage

| Item | Root cause | Evidence |
|---|---|---|
| F1a | When pairing fails, BlueZ drops the link; Qt reports `RemoteHostClosedError` / `UnknownError`, which `mapLinkError` turns into `ble.connect_failed`; `NusLink::attemptFailed` retries it until the 30 s deadline. Pair button and pairing help appear only for `ble.not_paired` / `ble.pairing_failed`. | `libs/hw/ble/src/qt_ble_api.cpp:78-126`, `libs/hw/ble/src/nus_link.cpp:136-225`, `app/gui/src/viewmodels/connection_view_model.cpp:155-218`, `libs/core/src/error.cpp:841-855` |
| F1b | No pairing agent of our own: the implicit pairing on the CCCD write needs the desktop's default agent; GNOME registers it only while its Bluetooth settings are open (and even that failed in the tester's 23 Nov run). | `qt_ble_api.cpp:753`, ADR-0084, `docs/en/bluetooth.md:72-99` |
| F2 | `chester-lrw-cable.svg` is still the ADR-0076 placeholder (dashed frame + symbol); APP / LTE got schematic drawings in plan 0051 (ADR-0380). | `app/gui/assets/wizard/README.md` |
| F3 | Deliberate: ADR-0353 lists no STM32L010 entry (same DEV_ID as the family part, smaller data EEPROM). | `libs/device/src/profiles/stm32_parts.h:11-13, 98-164` |
| F5 | The own-session path of plan 0060 B5 passes only the status: `recordFirmware(…, std::nullopt)`; `AppViewModel::diagEnvironment()` copies only `->status`. | `libs/diag/src/environment.cpp:352-365, 474`, `app/gui/src/viewmodels/app_view_model.cpp:1369-1389`, `libs/diag/include/hwio/diag/environment.h:110` |

## Goals / Non-goals

Goals: every open finding of the rc.6 report that is a defect is fixed in rc.7, verified by automated tests where a
fake exists and by a hardware check listed below. Non-goals: flashing over Bluetooth (F4), APT repository, bundled
J-Link Software, auto-install of updates, test-report location (report decisions D1, D2, D4, D5, D7: not decided
here).

## User experience

### F1 — Bluetooth pairing (Linux)
- **Connect to an unpaired CHESTER** (GUI): the app pairs first (explicit pairing, ADR-0471) and shows its own
  **passkey dialog**: title "Bluetooth pairing", text "Enter the passkey of %1 (CHESTER %2).", field prefilled
  with the profile's default passkey hint value (`123456`, ADR-0084), note "The passkey is 123456 unless it was
  changed when the device was configured.", buttons [Pair] / [Cancel]. Cancel → `ble.pairing_cancelled`
  (existing code if present, otherwise `ble.pairing_failed` with "Pairing was cancelled."). The status line shows
  "Pairing…" meanwhile.
- **Pairing fails** (wrong passkey, device rejects, link dropped during pairing): no retry loop; error
  `ble.pairing_failed` — message "Pairing with %1 failed.", cause "The passkey was wrong or the device rejected
  the pairing.", suggestion "Check the passkey and try again with Pair. If the device was paired with another
  computer before, remove it there or reset its bond." The Pair button and the pairing help are shown
  (existing `pairingError()` path).
- **Agent could not be registered** (no system bus, BlueZ too old, Flatpak sandbox): behaviour as today (desktop
  agent), the app logs one warning; when pairing then fails without a prompt → existing `ble.no_pairing_agent`.
- Windows and macOS: unchanged (the OS asks).

### F2 — LoRaWAN connector drawing
Schematic line drawing in the style of ADR-0380: CHESTER board outline, the LoRaWAN module with its programming
connector highlighted in the accent colour with the J-Link flat cable, the APP / LTE connectors muted; light and
`-dark` variant; no text. Position of the module connector is schematic and must be checked on a real board
(open point O2).

### F3 — CHESTER-Z
A chip-list entry **"CHESTER-Z"** (display name; detail "STM32L010…, <flash> KiB") in the STM32 chip picker, the
CLI `hwio stm32 chips` and `--chip chester-z`. The family entries' hint changes from "Not for STM32L010" to
"Not for STM32L010 — for CHESTER-Z use the CHESTER-Z entry".

### F5 — Diagnostics
The J-Link list shows the firmware string the app's own tab read (e.g. "J-Link EDU Mini V1 compiled Sep 23 2026")
with the status, instead of an empty text.

## CLI

- `hwio ble pair -a ID [--passkey N]` (Linux): registers the agent for the command's lifetime. Without
  `--passkey`: on a TTY it prompts "Passkey for CHESTER %1 [123456]: " on stderr (Enter = default); without a TTY
  or with `--json` it does **not** prompt: error `ble.pairing_failed` with suggestion "Run again with --passkey N."
  (exit code of `ble.pairing_failed`, unchanged). The passkey is never echoed in `--json` or logs (ADR-0186).
- `hwio ble console` / `ble command` on an unpaired device: same agent and prompt rules as `ble pair`; they accept
  `--passkey` too.
- `hwio mcp`: stdin is the transport — never prompts; MCP `ble_connect` (if present) accepts an optional
  `passkey` argument, otherwise returns the pairing error.
- `hwio stm32 chips` lists `chester-z`; `--chip chester-z` accepted by `stm32 flash / erase / unlock`.

## Design

### F1a — Pairing failure during connect
- `NusLink` remembers that the current attempt reached `onLinkConnecting(id, true)` (CCCD write pending) on an
  **unbonded** device (`isPaired()` false). A link error in that state is a pairing failure: `attemptFailed`
  maps it to `ErrorCode::BlePairingFailed` (or `BleNoPairingAgent` when no agent prompt was seen within
  `noAgentWindow`, existing logic in `pairingFailure`, `qt_ble_api.cpp:153-170`) and **does not retry**.
- `m_pairingWait` is reset at the start of every attempt (today only cleared in `attemptFailed`).
- Fake BLE: device field `pairingDrop: true` (link drops after `onLinkConnecting(true)` while unpaired),
  `passkeyRequest: "<passkey expected>"` (the fake raises an agent passkey request and pairs only when the answer
  matches). New scenarios `tests/ble_scenarios/pairing_drop.json`, `passkey.json`, `passkey_wrong.json`.

### F1b — Own BlueZ agent (ADR-0471, ADR-0472)
- New Linux-only class `hwio::hw::ble::BluezAgent` in `libs/hw/ble/src/linux/` (QtDBus, `Qt6::DBus` linked only
  on Linux): exports `org.bluez.Agent1` at `/com/hardwario/monitor/agent` on `QDBusConnection::systemBus()`,
  registers with `org.bluez.AgentManager1.RegisterAgent(path, "KeyboardOnly")`, **not** as default agent;
  unregisters in its destructor (RAII). Owned by `QtBleApi` (one per process), lives on the BLE thread.
- BlueZ uses the agent of the D-Bus sender that called `Device1.Pair`. Qt Bluetooth's `requestPairing` calls
  `Pair` over the same `systemBus()` connection, so our agent answers. Therefore the first connect to an unbonded
  device calls `requestPairing` **before** the CCCD write (Linux only). Verified on hardware (step H1) before the
  GUI work is finished; if Qt's call does not go through the shared connection, `BluezAgent` calls
  `Device1.Pair` itself.
- `RequestPasskey(device)` is answered asynchronously (`QDBusMessage::setDelayedReply`): the agent emits
  `passkeyRequested(id)` through the existing BLE event path (queued, no direct call into Qt objects of other
  threads); the session answers via `BleSession::providePasskey(id, std::optional<std::uint32_t>)`; no answer
  within 60 s or `nullopt` → `org.bluez.Error.Canceled`. Other Agent1 methods: `RequestConfirmation` /
  `DisplayPasskey` → reject (CHESTER uses passkey entry), `Cancel` → closes the dialog, `Release` → logged.
- Passkey: 6 digits 0–999999 (BlueZ uint32); values outside → validation error in dialog / CLI. Never stored,
  never logged; log lines say `passkey=<redacted>`.
- GUI: `ConnectionViewModel` gains `passkeyRequested(QString deviceName, QString defaultPasskey)` and
  `Q_INVOKABLE submitPasskey(QString)` / `cancelPasskey()`; QML `PasskeyDialog.qml` (thin, no logic).
- CLI: `ble_commands.cpp` passes a `PasskeySource` (option value, TTY prompt via `std::getline` on stdin when
  `isatty`, or none) into the session.

### F2 — Drawing
`app/gui/assets/wizard/chester-lrw-cable.svg` and `chester-lrw-cable-dark.svg` (Git LFS, existing pattern),
README table row: "schematic (ADR-0380)". `WizardIllustrations` / `tst_wizard.qml` already cover the slot.

### F3 — CHESTER-Z entry (ADR-0473)
`stm32_parts.h`: new `l0Part` entry id `chester-z` with the real part's J-Link device name (from `flash.sh` of
`hio-chester-z-v1.4.0.zip`, open point O1) and an `l0Memory` entry with the STM32L010's data EEPROM size;
`maxStm32Parts` checked. Placed after the family entries so existing ids keep their order. Display and hint
strings via `QT_TRANSLATE_NOOP("hwio::device", …)`.

### F5 — Firmware text
`diag::EnvironmentContext::ownSessionFirmware` returns `std::optional<OwnProbeFirmware>`
(`struct OwnProbeFirmware { FirmwareStatus status; std::string firmware; }`, diag header — no `libs/device`
type in diag). `AppViewModel::diagEnvironment()` copies `probeFirmwareNotice()->probeFirmware`; `environment.cpp`
passes it to `recordFirmware()`.

## Decisions requiring user confirmation

| # | Question | Decision (by user) | ADR |
|---|---|---|---|
| U1 | F1: own pairing agent in 2.0, or only the error fix | **Error fix and own agent** (2026-12-08) | ADR-0471, ADR-0472 |
| U2 | F3: CHESTER-Z own entry or clarify the hint | **Own entry "CHESTER-Z"** (2026-12-08) | ADR-0473 |
| U3 | Plan 0060 B1 / B2 | **Both implemented** as approved in plan 0060 (2026-12-08) | ADR-0424, ADR-0425 |
| U4 | Plan 0057 for B1 | **Merge plan 0057 into main first** (2026-12-08) | — |
| U5 | Release | **2.0.0-rc.7** (2026-12-08) | — |
| U6 | F4 flash over Bluetooth in 2.0 | **No** (2026-12-08) | — |
| U7 | F1: Qt's `Device1.Pair` call times out after the default ~25 s D-Bus timeout | **The app calls `Device1.Pair` itself with a 60 s timeout** (Linux, own agent registered; 2026-12-08: "Yes, 60 s") | ADR-0471 |
| U8 | F1: NusLink's 60 s pairing deadline fires before the app's 60 s `Device1.Pair` timeout on the connect path | **Pairing deadline 65 s** when the link pairs an unbonded device first, so the `Pair` timeout ("passkey not entered in time") ends it (2026-12-08: "Yes, 65 s") | ADR-0471, ADR-0482 |
| U9 | Plan 0060 B2: the boot settle adds 3 s to the J-Link connect timeout (35.5 → 38.5 s, 80.5 → 83.5 s) | **Accepted** (2026-12-08: "Yes, keep it") | ADR-0425, ADR-0482 |

## Implementation steps

- [x] S0 Merge `strnad/impl-0057-generic-nordic` into main (PR); `update_translations`; build, ctest, tidy.
      Done 2026-12-08: merge commit fd274e97 (linux-debug ctest 2322/2322, linux-tidy clean, 0 unfinished).
- [x] S1 F1a pairing failure mapping + fake BLE fields + tests (`NusLink.DropDuringPairingIsPairingFailed`,
      `NusLink.DropDuringPairingDoesNotRetry`, `NusLink.PairingWaitResetPerAttempt`, CLI e2e
      `FakeBleCli.PairingDropReportsPairingFailed`, GUI `ConnectionViewModel` shows Pair).
      Done 2026-12-08 (branch `strnad/impl-0069-f1-ble-pairing`): rule in `NusLink::attemptFailed` via
      `detail::linkPairingFailure` (`libs/hw/ble/src/pairing_errors.*`, `LinkTiming::noAgentWindow`); not on macOS
      (`isPaired()` unknown there); `ble.no_pairing_agent` added to `isFatalBleError`; fake `pairingDrop`,
      `pairing_drop.json`; GUI test `BleGuiTest.PairingDropShowsPair`, `BleSessionTest.UnbondedDropDuringPairing…`.
- [ ] S2 F1b `BluezAgent` + explicit pair before the CCCD write (Linux) + CLI `--passkey` / prompt + GUI dialog.
      Unit tests against the fake (`passkey.json`, `passkey_wrong.json`), CLI e2e for TTY-less `--json` without
      `--passkey`; a D-Bus-free build on Windows / macOS. Hardware check H1 before S2 is marked done.
      Implemented 2026-12-08, **hardware check H1 pending**: `libs/hw/ble/src/linux/bluez_agent.*`
      (QDBusVirtualObject), `passkey_requests.*` (shared with the fake), `IBleListener::onPasskeyRequested/
      Cancelled`, `IBleApi::providePasskey`, `BleEvent` `PasskeyRequest/PasskeyCancelled`, `ProvidePasskey`
      command, `BleSession::providePasskey` + `passkeyRequested/Cancelled` (unanswered requests cancelled at once),
      `BleProfile::defaultPasskey`, `ConnectionViewModel` dialog API + `qml/shell/PasskeyDialog.qml`,
      `BleService::pair` passkey callback, CLI `--passkey` / TTY prompt. Windows / macOS builds not run here.
      H1: check that the 60 s Pair call reaches our agent.
- [x] S2a U7: `Device1.Pair` called by the app (`QDBusConnection::systemBus()`, async call, 60 s timeout, the
      same constant as the passkey request expiry) instead of Qt's `requestPairing` on Linux when our agent is
      registered; errors mapped as before; test with the fake; H1 checks it on hardware.
      Done 2026-12-08 (branch `strnad/impl-0069-f1-pair-timeout`): `libs/hw/ble/src/linux/bluez_pair.*`
      (`BluezPairing`: async `GetManagedObjects` → adapter whose `Address` is Qt's local adapter → device path
      `<adapter>/dev_XX_…`, then async `Device1.Pair` with `passkeyTimeout`); `QtBleApi::startPairing` uses it
      when the own agent is registered (per-request token against stale replies). Mapping: success /
      `AlreadyExists` → paired; `Authentication*` and other errors → as Qt's `PairingError`; `NoReply` → "passkey
      not entered in time"; adapter or device object not found → `ble.pairing_failed` (no fallback to Qt).
      Unit tests `BluezPair.*` (pure functions); the D-Bus call is checked in H1. No new strings.
- [x] S2b U8: `LinkTiming::pairingDeadline` 65 s (> `passkeyTimeout` 60 s, `static_assert`); test that a passkey
      left unanswered ends with "passkey not entered in time", not `ble.not_paired`.
      Done 2026-12-08: `pairingDeadline = passkeyTimeout + pairingDeadlineMargin` (5 s) and the `static_assert` in
      `nus_link.h`; CLI `connectSafetyTimeout` 95 → 100 s (30 + 65 + 3 s, `static_assert`), CLI `pairTimeout` 95 s and
      GUI `BleService::pairTimeout` 90 s kept (`static_assert`s). `FakeScenario::passkeyTimeout` (tests only); an
      expired request reports "passkey not entered in time" as `QtBleApi` does. Test
      `FakeBleApi.UnansweredPasskeyEndsBeforeThePairingDeadline` (scaled times: expiry 300 ms, deadline 3 s; the real
      values pinned). Docs `docs/*/bluetooth.md`: passkey within 60 s, the connection waits up to 65 s. No new strings.
- [x] S3 F2 drawings (light, dark), README row; `tools/check-lfs.sh`.
      Done 2026-12-08: `chester-lrw-cable.svg` / `-dark.svg` (Git LFS) drawn like the APP / LTE pair (same board,
      holes, J-Link, APP and LTE headers muted at the same places); the `LRW` header in the accent colour on the right
      board edge below `LTE` (O2), pin-1 triangle as in the references, cable passing right of the LTE header. Only
      deviation from the LTE layout: the right lower module outline moved left of the LRW header (LoRaWAN module).
      Dark file = light file with the reference palette substituted. README: placeholder list and table row updated.
- [x] S4 F3 CHESTER-Z entry, hint texts, tests (`stm32_e2e_test.cpp`, `probe_picker_test.cpp`, `tst_stm32.qml`),
      docs `docs/*/flashing.md`.
      Done 2026-12-08 (branch `strnad/impl-0069-f3-chester-z`), **hardware check H4 (flash a CHESTER-Z) pending**
      (no board available):
      `chester-z` after the family entries, J-Link `STM32L010K8`, 64 KiB flash, 8 KiB RAM, data EEPROM 256 B
      (0x08080000-0x080800FF; RM0451 table 8, STM32L010K8/R8 datasheet "256-byte EEPROM"; DEV_ID 0x417 = category
      3 in RM0451 DBGMCU_IDCODE; NVM interface, keys and pages as cat. 3);
      `maxStm32Parts` 32 unchanged (10 parts). Family hints: "Not for STM32L010: for CHESTER-Z, use the CHESTER-Z
      entry." Same DEV_ID and flash size: new `stm32PartsByChip()` / `stm32PartsText()`; `hwio stm32 info` chip line
      "one of … / … (cannot be told apart)" and JSON `candidates` (CLI and MCP `stm32_info`, `chip` unchanged = the
      first); `target.wrong_chip` names every candidate; `targetOfChip()` prefers the selected target and gives none
      for an ambiguous STM32 die; identify names the selected part. Docs `docs/*/flashing.md` (five languages),
      `docs/en/cli.md`. New strings for S7. DEV_ID 0x417 and the EEPROM from RM0451 Rev 3, DS12324 and CMSIS (see O1);
      no CHESTER-Z available (the board on 801047277 is a CHESTER-S1: read-only regression check only).
      Fix 2026-12-08: the GUI `FlashViewModel::foundChipTarget()` took the first matching STM32 target, so a
      `target.wrong_chip` with DEV_ID 0x417 / 64 KiB offered **Use STM32L0 cat. 3, 64 KiB** and never CHESTER-Z;
      now, as `targetOfChip()`, it gives none when more than one target matches (no **Use <chip>**, the user picks
      the entry). Test `Stm32FlashTest.WrongChipOffersNoActionWhenTheChipIsAmbiguous`; docs `docs/*/flashing.md` and
      `docs/*/troubleshooting.md` (`target.wrong_chip`) say so in five languages. No new strings.
- [x] S5 F5 firmware text, test `Environment.OwnSessionFirmwareTextIsReported`. Done: the lookup returns
      `diag::OwnProbeFirmware` (status + string); the string reaches `EnvironmentFacts` and the report's J-Link
      list (`report.cpp` "firmware … (status)" line). No new strings.
- [x] S6 Plan 0060 B1 and B2 (that plan's steps; after S0). Done 2026-12-08: commit 6df624f1 (hardware check pending).
- [x] S7 Translations cs/de/pl/sk (one pass, last), docs `docs/*/bluetooth.md` (five languages), troubleshooting
      topics, release notes `packaging/release-notes/v2.0.0-rc.7.md`, plan 0060 B6 together.
      Done 2026-12-08: `update_translations` found 22 new or changed entries per language (passkey dialog and
      pairing errors, CHESTER-Z entry and the eight family hints, the two RTT power-cycle texts of plan 0060 B1;
      B2 adds no GUI strings, its CLI warning is English), all translated in cs / de / pl / sk ("Pair" / "Cancel"
      from lupdate's same-text heuristic kept); 8 obsolete hint entries removed; `hwio_en.ts` unchanged.
      Docs: `docs/*/troubleshooting.md` (five languages) `target.rtt_buffer_not_found` power-cycle cause and
      suggestion and the late buffer 0 / 1 fallback, `target.wrong_chip` names every candidate; de / pl / sk
      `ble.pairing_failed` quotes aligned with the catalogs; `bluetooth.md` and `flashing.md` checked in the five
      languages (same content after F1, S2a, S2b, F3; no drift). `docs/en/cli.md` (`--passkey`, `noOutput`) and
      `docs/en/mcp.md` (`no_output`). Release notes `v2.0.0-rc.7.md`. Version: from the git tag only
      (`cmake/HWioVersion.cmake`, metainfo templated); the signed tag `v2.0.0-rc.7` is the maintainer's step
      (`packaging/RELEASE.md`), not created here.

Parallelism: S0 first. Then S1+S2 (one agent, same files), S3, S4, S5, S6 can run in separate worktrees; S7 last.

## Tests and verification

- `nice -n 19 ionice -c 3` for every build; ≤ 3 streams × 5 jobs. `linux-debug` build + ctest, `linux-asan`,
  `linux-tsan` (BLE agent threading), `linux-tidy` zero findings, `all_qmllint`, `check_translations` 0
  unfinished, clang-format, `tools/check-lfs.sh`, `tools/check-includes.sh`. CI Windows / macOS builds pass
  (QtDBus only on Linux).
- **Results (2026-12-08):**
  - `linux-debug` ctest on 5d2634d1: 2376 / 2376; after S7 (454c8d0b): 2376 / 2376.
  - `linux-asan` full run on 9e95388f: 2367 / 2369; the two failures (`OwnerThread.ThirtyTwoWaitsOnAFastStreamDoNotStall`,
    `McpControllerTest.TokenFileErrorAndRegenerate`) came from machine load (load average about 25) and passed 3 / 3
    on a quiet machine on 5d2634d1.
  - `linux-tsan`: per feature (BLE tests, B1 / B2 RTT and device tests) during S1–S6; full run after S7 (454c8d0b): 2297 / 2297 (the tsan preset runs fewer tests than linux-debug).
  - After S7: `linux-tidy` zero findings, `all_qmllint` clean, `check_translations` 0 unfinished in cs / de / pl /
    sk and catalogs up to date, clang-format-21 clean, `tools/check-includes.sh` and `tools/check-lfs.sh` pass.
  - Not run here: CI Windows / macOS builds (D-Bus-free build of `libs/hw/ble`).
- Hardware (Ubuntu GNOME, CHESTER, J-Link; Matej or the tester):
  - H1 unpaired CHESTER (bond removed on both sides): GUI connect → app passkey dialog → paired → console; wrong
    passkey → `ble.pairing_failed` with Pair; `hwio ble pair -a ID` prompt and `--passkey`; GNOME settings
    closed and open.
  - H2 LoRaWAN guide shows the drawing (light and dark theme).
  - H3 Diagnostics with the console open shows the J-Link firmware string.
  - H4 CHESTER-Z flash through the new entry (if a board is available).
  - H5 plan 0060 B2: reset + `kernel uptime` ×10 all answer.

## Reply drafts to the tester (Czech; not posted — for the user to send)

- F1: „V rc.7 si aplikace i `hwio ble pair` na Linuxu řeknou o passkey samy (okno v aplikaci, dotaz v terminálu
  nebo `--passkey`). Když párování selže, hláška říká, že selhalo párování, a nabídne Spárovat.“
- F2: „V průvodci LoRaWAN je nakreslený CHESTER se zvýrazněným konektorem modulu.“
- F3: „CHESTER-Z má v seznamu čipů vlastní položku CHESTER-Z.“
- F5: „Diagnostika ukazuje verzi firmwaru J-Linku i tehdy, když ho používá otevřená konzole.“
- Item 3 (0,5 s po resetu): „Konzole je v rc.7 připravená až po naběhnutí firmwaru; příkaz poslaný hned po resetu
  počká.“

## Risks and open points

- **O1** (resolved 2026-12-08) CHESTER-Z MCU: **STM32L010K8**. Source: `flash.jlink` in `hio-chester-z-v1.4.0.zip`
  (docs.hardwario.com/download), `device STM32L010K8`; docs.hardwario.com calls the board **CHESTER-Z1**
  (schematic R2.1: "STM32L010 MCU"). The connected board (J-Link EDU Mini 801047277) reads DEV_ID 0x417,
  REV_ID 0x1038, 64 KiB flash, RDP level 0, i.e. the cat. 3 die; the data EEPROM size must come from ST's
  STM32L010K8 datasheet (not from the cat. 3 entry's 2048 B).
  **Correction (2026-12-08, user):** the board on J-Link EDU Mini 801047277 is a **CHESTER-S1**, not a CHESTER-Z;
  its reading is the S1's chip and no evidence for the CHESTER-Z. No CHESTER-Z is available. The STM32L010K8 data
  come from ST only: RM0451 Rev 3 (table 1: STM32L010x8 = category 3; DBG_IDCODE: category 3 DEV_ID 0x417; table 8:
  data EEPROM 0x08080000-0x080800FF, 256 B; 128 B pages, F_SIZE at 0x1FF8007C), the STM32L010K8/R8 datasheet
  (DS12324; the copy read on st.com carries the footer "DS12325 Rev 3": 64 KiB flash, 8 KiB SRAM, 256 B EEPROM) and
  CMSIS `stm32l010x8.h` (DATA_EEPROM_BASE 0x08080000, DATA_EEPROM_END 0x080800FF).
- **O2** (resolved 2026-12-08) LoRaWAN programming connector: SWD header labelled **`LRW`** (10-pin, 2×5, 1.27 mm,
  red wire = pin 1 toward the black dot), on the **right board edge**, directly **below the `LTE` header**, right of
  the LRW module (Murata CMWX1ZZABZ, below the LTE module in the top right corner) and above the BTN/LED connector.
  Source: docs.hardwario.com CHESTER R3.4 top layout image and "LoRaWAN modem over J-Link" page.
- **R1** If BlueZ routes the passkey request of an explicit `Pair` to the default agent instead of ours, S2 falls
  back to calling `Device1.Pair` from `BluezAgent`'s own connection (H1 decides). Registering as **default**
  agent is not planned (it would take over the desktop's agent while the app runs) and needs a new decision.
- **R2** Flatpak / Snap builds may have no access to `org.bluez` agent registration: the agent is optional and
  the old behaviour remains.
