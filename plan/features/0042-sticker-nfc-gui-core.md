# 0042 — STICKER over NFC: GUI core (NFC transport, STICKER tab, Info, Commands, Configuration)

- **Status:** In progress (steps 1–4 implemented 2026-12-01; approved 2026-11-06 by Matej Strnad)
- **Milestone:** release **2.1**, not 2.0.0 (user decision 2026-12-01: "it will be part of 2.1"); STICKER NFC (plan 2 of 3, ADR-0349)
- **Author:** Matej Strnad (with Claude), 2026-11-06
- **Related ADRs:** ADR-0340–ADR-0351; ADR-0003, ADR-0027, ADR-0043, ADR-0049, ADR-0059, ADR-0061, ADR-0081,
  ADR-0172, ADR-0228; *added 2026-11-24:* ADR-0386, ADR-0387 (plan 0052, views instead of dialogs), ADR-0067 (wizard
  engine), ADR-0411 (alarm editor is a wizard view)
- **Amendment 2026-11-24:** the alarm add/edit screen is a wizard view, not a dialog (user decision 2026-11-23,
  ADR-0411); all other screens of this plan follow plan 0052 (content in the page area, only `ConfirmDialog`
  confirmations stay modal). Amended passages are marked "2026-11-24".
- **Amendment 2026-12-01 — Approved (Matej Strnad, 2026-12-01):** debug tools in Expert mode instead of an "Advanced
  tools" toggle (ADR-0455); the alarm wizard's open points decided (ADR-0456); device bar, page shortcuts and automatic re-read
  (ADR-0459); point 8 (2026-12-01): quitting asks about unsaved configuration changes. See
  [Amendment 2026-12-01](#amendment-2026-12-01).
- **Depends on:** [0041](0041-sticker-nfc-backend-cli.md) (all backend operations, `StickerSession`, `KeyStore`)

## Context

0041 delivers STICKER over NFC for the CLI and MCP. This plan brings the everyday GUI flows of the HARDWARIO Manager
app (`~/src/manager`, `lib/hardwario/sticker/screens/sticker_section_screen.dart`, `sticker_commands_screen.dart`,
`sticker_config_screen.dart`, `widgets/config_sections.dart`, `docs/app-features-en.md`) to Monitor. The rest of the
Manager features (templates, batch, history, 1-Wire, LoRaWAN keys, vendor changes, debug tools) are plan 0043.

## Goals / Non-goals

**Goals**
1. "Connect via J-Link | Bluetooth | NFC" with a reader list and live tag state (ADR-0348).
2. A STICKER device tab per serial with pages **Info**, **Commands**, **Configuration** (Tools page shell for 0043).
3. Settings → STICKER: key file (path, status: N devices, warnings), "Advanced tools" toggle (ADR-0351, used by 0043).
4. Unknown-device view (serial not in the key file): explains, offers "Choose key file", shows plain basic info and
   claim info.
5. All texts translated (en, cs, de, pl, sk); qmllint clean; Qt Quick tests.

**Non-goals:** everything in 0043; ATELOS claim; QR.

## User experience

### Choose device → NFC
- Reader list (name, "tag present" / "no tag"); none → empty state with "No NFC reader. Connect one; on Linux install
  pcscd and libccid, then re-plug it." + "Run checks" (Doctor). Single reader is pre-selected.
- Status line: "Place the STICKER on the reader." → "Reading STICKER…" → opens the tab. A second STICKER placed later
  opens another tab; a tab whose tag left the reader shows "Not on the reader — place it back to continue" and keeps
  its last read data (read-only) until closed.

### STICKER tab — Info (Manager "Device info")
- Header card: name (from key file), serial, firmware, config version, claim state, device status flags as chips,
  battery, last fault; "Read again".
- Radio state card (`get_radio_state`): kind LoRaWAN/P2P, join state, link check, counters.
- Sensors card (`sample` result on demand: "Measure now").

### Commands page
List grouped as in Manager: *Tools* (Sync time, Sample data, LoRaWAN join, Buzzer), *Maintenance* (Save settings,
Reboot, Reset counters, Calibration mode), *Reset* (Device reset, LoRaWAN reset, Factory reset). Destructive ones use
`ConfirmDialog` with the consequence spelled out ("The device restarts and loses its LoRaWAN session."). Progress:
"Waiting for the STICKER to restart (up to 2 min)…" during the reboot window, with Cancel. Result shown inline with the
Manager's per-command result rendering (`widgets/sticker_command_views.dart`).

### Configuration page (Manager `sticker_config_screen.dart`)
- "Read from device" (paged `get_config`) fills the form; sections: **LoRaWAN**, **Measurement & reporting**,
  **Sensors**, **History**, **Alarms** (list + add/edit/delete dialog with the Manager alarm-wizard steps),
  **Keys** (LoRaWAN keys, masked with reveal).
  - *Amended 2026-11-24 (ADR-0411):* **Alarms** = list + "Add alarm" / "Edit" / "Delete". Add and Edit open a
    **wizard view** in the tab's page area (the tab's `WizardViewModel`, ADR-0386; `WizardView.qml`) with the Manager
    alarm-wizard steps — not a dialog and not a single content view. Finishing the wizard changes the form only
    (the alarm row is highlighted as changed; nothing is sent until "Save to device"); Cancel leaves the form as it
    was. While another wizard of the tab runs the alarm wizard is refused and the running one is shown; the rail
    stays usable (Configuration can be looked at while the alarm wizard is open). Delete asks with `ConfirmDialog`
    (plan 0052 keeps confirmations modal).
- Changed fields are highlighted; pinned action bar: "Save to device" (writes only changed fields, `save` on the last
  frame; the device restarts), "Revert to read values", payload-size meter (frames needed).
- Validation from the settings schema (ranges, enums, hex lengths) before anything is sent; invalid fields block save.
- Unsaved changes guard on tab close / page switch / tag change (`ConfirmDialog`: Discard / Stay).
- History section shows the coverage estimate (Manager `history_coverage.dart`).

## CLI

None (0041 covers it).

## Design

- `app/gui/src/workers/nfc_service.*`: lazily owns the `ReaderMonitor` (0041) — like `ble_service`; exposes reader
  list to QML through `NfcReaderListModel`.
- ViewModels (`app/gui/src/viewmodels/`): `nfc_picker_view_model`, `sticker_tab_view_model` (owns the
  `StickerSession`, state, basic info, key lookup), `sticker_info_view_model`, `sticker_commands_view_model`,
  `sticker_config_view_model` (form model built from `ConfigModel` schema: one `QAbstractListModel` per section with
  role `value`, `readValue`, `changed`, `valid`, `error`; alarm list model). No protocol logic in QML.
- `DeviceTabViewModel::transport` gains `"nfc"`; `PageRegistry` filters pages by transport/profile; built-in STICKER
  pages registered in `pages/builtin_pages.*`.
- QML: `qml/shell/NfcReaderList.qml`, `qml/sticker/InfoPage.qml`, `CommandsPage.qml`, `ConfigPage.qml`,
  `config/*Section.qml`, `AlarmDialog.qml`, `UnknownStickerView.qml`; Settings `qml/settings/StickerSection.qml`.
  Components reused: `SettingsRow`, `HButton`, `ConfirmDialog`, `WarningBanner`, `ErrorPanel`, `StepSpinBox`, flash
  "card" layout (ADR-0049).
  - *Amended 2026-11-24 (ADR-0411):* no `AlarmDialog.qml`. The alarm editor is a wizard: a C++ wizard class
    (ADR-0067, e.g. `StickerAlarmWizard` in `app/gui/src/wizard/`, id `sticker-alarm`) registered in the
    `WizardRegistry` and run by the STICKER tab's `WizardViewModel` (ADR-0386); its steps follow the Manager alarm
    wizard; field-editing steps use controls in `qml/sticker/config/` hosted by `components/WizardView.qml`. On Finish
    the wizard writes the alarm into `sticker_config_view_model`'s alarm list model (form only). Only
    `ConfirmDialog` stays a dialog (destructive commands, delete alarm, unsaved-changes guard, the wizard's own
    Cancel question).
    `UnknownStickerView.qml` is a view of the tab's page area, not a dialog (plan 0052).
- Settings keys: `sticker/keysFile` (path), `sticker/advancedTools` (bool), `ui/lastTransport` value `nfc`.
- Errors shown with `ErrorPanel` (`hwio::Error` from 0041); `nfc.no_reader` and `dependency.pcsc_not_found` link to
  the Troubleshooting wizard / Doctor.

## Decisions requiring user confirmation

| Question | Options | Decision (by user) | ADR |
|---|---|---|---|
| GUI entry | third transport / separate page | Third transport | ADR-0348 |
| Tag lifted off the reader | keep tab read-only / close tab | Keep tab read-only (unsaved edits kept) | — |
| "Write without saving" | offer / only "Save to device" | Only "Save to device" | — |
| Commands grouping | as listed / Manager order | As listed (Tools, Maintenance, Reset) | — |
| Alarm add/edit screen (*added 2026-11-24*) | wizard view / single content view / dialog | Wizard view, Manager alarm-wizard steps (2026-11-23) | ADR-0411 |

## Implementation steps

- [x] 1. `NfcService`, `NfcReaderListModel`, picker ViewModel; NFC segment in `ChooseDevicePage.qml`.
- [x] 2. STICKER tab ViewModel + page filtering in `PageRegistry`; unknown-device view; Settings → STICKER section.
- [x] 3. Info page.
- [x] 4. Commands page with confirmations and reboot-window progress.
- [x] 5. Configuration form model + sections + alarm dialog + action bar + unsaved guard.
      *Amended 2026-11-24 (ADR-0411):* "alarm dialog" → alarm **wizard** (wizard class with the Manager alarm-wizard
      steps, run in the tab's wizard view; ViewModel unit tests for its steps and validation).
- [x] 6. Translations (en/cs/de/pl/sk), glossary update. *2026-12-02: cs / de / pl / sk complete, glossary rows added.*
- [ ] 7. Qt Quick tests (fake NFC scenarios), ViewModel unit tests; screenshots for docs (LFS).
- [x] 8. User docs: GUI part of "STICKER over NFC". *2026-12-01: en / cs / de / pl / sk; screenshots open.*

## Tests and verification

- ViewModel unit tests on the fake PC/SC scenarios from 0041; Qt Quick tests for picker, commands confirm, config
  validation and unsaved guard.
- *Added 2026-11-24 (ADR-0411):* alarm wizard — unit tests of the wizard class (steps, back/next, validation, Finish
  changes the form only, Cancel changes nothing); Qt Quick test: add and edit an alarm in the wizard view, rail switch
  to Configuration and back keeps the step, second wizard in the tab refused, delete via `ConfirmDialog`, wizard
  footer fits at 960 × 600 in Czech (as plan 0052).
- `all_qmllint`, clang-tidy, ASan/TSan, `check_translations`.
- Manual on Linux with the ACR1552: read config, change interval, save, reboot window, tag removed mid-read; Windows and
  macOS smoke test.

## Risks and open points

- The configuration form is the largest UI piece (75 settings); keep it schema-driven so firmware changes do not need
  QML changes beyond labels.
- Field-on-continuously behaviour (0041 risk 2) shows up as UX: the tab must say clearly when to lift and re-place the
  STICKER if field cycling does not recover it.
- *Open points added 2026-11-24 (alarm wizard, ADR-0411; to be decided with the user before step 5):*
  1. How the field-editing steps map onto the ADR-0067 step kinds (an `Embedded` step with a named alarm-fields
     control, or a new step kind).
  2. How the launcher tells the wizard "add" or "edit alarm N" (today `WizardLauncher` passes a wizard id and, for
     troubleshooting, an `ErrorInfo`).
  3. What happens to an open alarm wizard when the form is replaced underneath it: "Read from device", "Revert to read
     values", the tag changing, or the tab going read-only because the tag left the reader (cancel the wizard / keep
     it and apply to the new form / ask).
  4. Whether the unsaved-changes guard counts an open alarm wizard as unsaved changes.

## Amendment 2026-12-01

- **Status:** Approved (2026-12-01, Matej Strnad). ADR-0455, ADR-0456 (Accepted).

1. **No "Advanced tools" toggle (ADR-0455, amends ADR-0351).** Goal 3 becomes: Settings → STICKER: key file (path,
   status: N devices, warnings). The setting `sticker/advancedTools` is not created; the debug tools of plan 0043 are
   shown in Expert mode (plan 0045). Step 2 builds the Settings section without the toggle.
2. **Alarm wizard (ADR-0456), closing the four open points of 2026-11-24:**
   - field-editing steps are `Embedded` steps with named controls in `qml/sticker/config/`;
   - `WizardLauncher::start(wizardId, tabIndex, arguments)` with a `QVariantMap` (`{"mode": "add"}` /
     `{"mode": "edit", "index": N}`);
   - an open alarm wizard counts as unsaved changes: "Read from device", "Revert to read values", another STICKER on
     the reader and closing the tab ask with the existing guard (Discard cancels the wizard); a page switch does not
     ask;
   - when the STICKER only leaves the reader the wizard stays and Finish changes the form only.
3. **Field recovery prompt (plan 0041, addition 2026-11-24):** the tab shows `StickerSession` state `AwaitingReplace`
   as "Lift the STICKER and place it back." (status line of the tab and the progress of the running command).
4. **Tests added:** the guard with an open alarm wizard (Read from device / Revert / second STICKER / close tab →
   Discard cancels the wizard, Stay keeps it); the launcher argument (add, edit N, edit of a missing index refused);
   no debug-tools toggle in Settings; `AwaitingReplace` text.
5. **Device bar (ADR-0459, decided 2026-12-01):** the NFC STICKER tab's device bar offers "Read again" and "Choose
   another device" (through the unsaved-changes guard); no Connect / Disconnect.
6. **Page shortcuts (ADR-0459):** Ctrl+1–9 select the first to ninth page the current tab shows; rail hints follow.
7. **Automatic re-read (ADR-0459):** a STICKER tab reads its STICKER when the same serial is placed on the reader
   again, also after a cancelled reading or a hand-off of its session; tests for both, and for Ctrl+1 = Info in a
   STICKER tab with CHESTER tabs unchanged.
8. **Unsaved changes on quit (decided by Matej Strnad 2026-12-01, "Ask on quit only"; extends ADR-0456's guard, no
   new ADR).** Quitting HARDWARIO Monitor asks Discard / Stay (the existing `ConfirmDialog` guard) when any STICKER
   tab has unsaved configuration changes (form changes or an open alarm wizard); Discard discards them in every tab
   and quits, Stay keeps the app and the form. Switching device tabs and opening Settings do not ask. Closes open
   question 6 of step 5. Tests: ViewModel (quit with changes asks, Stay, Discard quits, no question without changes,
   tab switch / Settings do not ask) and Qt Quick.

## Implementation notes (2026-12-01)

Steps 1–4 (and their part of step 7: ViewModel unit tests and Qt Quick tests) by the implementation agent. Steps 5,
6, 8 and the screenshots are not done; every new user-visible string is marked translatable in English only
(`update_translations` was not run, so `check_translations` reports stale catalogs until step 6).

**What was built**

- `app/gui/src/workers/nfc_service.*` — `NfcService`: lazily creates the PC/SC backend (`AppOptions::nfcApiFactory`,
  default `device::createPcscApi`) and the one `ReaderMonitor`; the monitor runs while a reference is held (a visible
  NFC picker, a STICKER tab with a session); snapshots are drained on the GUI thread. Owned by `AppViewModel`
  (destroyed after the tabs, before the registry); `AppOptions::nfc = false` gives no NFC view.
- `viewmodels/nfc_reader_list_model.*`, `viewmodels/nfc_picker_view_model.*` — reader rows (name, tag present, "In use
  (tab N)"), the SAM slot of a combined reader hidden (as `hwio sticker`'s reader choice), single reader preselected,
  status line, read error; `readRequested` once per tag placement (re-armed when the tag leaves, the selection changes,
  the view shows again or Retry). QML: `qml/shell/NfcReaderList.qml`; `ChooseDevicePage.qml` "Connect via J-Link |
  Bluetooth | NFC"; `ui/lastTransport` accepts `nfc`.
- `viewmodels/sticker_tab_view_model.*` — `StickerTabViewModel` (`DeviceTabViewModel::sticker`): owns the
  `StickerSession`, basic info, key lookup; hands the keys to the worker as `sticker::DeviceKeys` in a `shared_ptr`
  (SecretKey clones, never text, never in QML) and calls `selectOwnerKey()` as the CLI; states Idle / Reading / Ready /
  Absent / Stopped; results of operations are delivered on the GUI thread from the session's `operationFinished` (no
  blocking `future.get()`); `AwaitingReplace` → "Lift the STICKER and place it back.", `RebootWait` → "Waiting for the
  STICKER to restart (up to 2 min)…" (status line of the tab and the command progress).
- When a tag is placed back, the old session's `get_basic_info` failed with the fake STICKER (a new simulated tag);
  the tab then reads the reader with a new session, which comes back to the same tab (same serial) — so "the same
  STICKER continues" works either way.
- `NfcService` forgets its reader snapshot when the last reference is released (a stale "tag present" would start a
  read that waits for a tag that is gone).
- `DeviceTabViewModel`: transport `nfc`, `configureNfc`, `adoptSticker`, `pageAvailable`; the tab is never a console
  tab (`session()`/`consoleSession()` stay null; Connect/Disconnect/reconnect are no-ops). `PageDescriptor::transports`
  (empty = every transport but `nfc`) + `PageRegistry::availableFor`; the rail, `setCurrentPage`, the wizard-close
  fallback and `configure*` follow it.
- Routing (ADR-0348 "opens or focuses a tab for its serial"): the session that read a STICKER goes to the tab that
  already shows that serial (it is shown), else the reading tab becomes its tab; a STICKER tab whose tag left shows
  "Not on the reader — place it back to continue" (data kept, read-only); when a tag is placed again it is read: the
  same STICKER continues, another one is read by a new session that goes to its tab or a new tab ("a second STICKER
  placed later opens another tab").
- `viewmodels/sticker_key_file.*` (`AppViewModel.stickerKeys`): setting `sticker/keysFile`, status, warnings (at most
  20 lines), reload when the file changed on disk. `qml/settings/StickerSection.qml` (section `sticker`, order 45).
  No `sticker/advancedTools` (ADR-0455).
- `qml/sticker/UnknownStickerView.qml`: a view of the page area (Loader in `PageHost.qml`), with [Choose key file…],
  basic info and claim info (plain channel).
- Info page: `viewmodels/sticker_info_view_model.*`, `qml/sticker/InfoPage.qml`; Commands page:
  `viewmodels/sticker_commands_view_model.*`, `qml/sticker/CommandsPage.qml`; value texts and scaling in
  `viewmodels/sticker_texts.*`; registration in `pages/sticker_pages.*` (pages `sticker-info`, `sticker-commands`,
  transports `{"nfc"}`).
- Tests: `app/gui/tests/viewmodels/sticker_gui_test.cpp` (GoogleTest) and `app/gui/tests/tst_sticker.qml`; both use a
  `FakePcscApi` injected through `AppOptions::nfcApiFactory`. `GuiTest::makeApp()` and `tst_gui.cpp` now always inject
  a simulated PC/SC service, so no GUI test binary can reach the machine's smart-card service.

**Implementation notes (small choices following existing patterns)**

- Info page fields as listed in the plan; claim state from device status bit 17 ("Open for claiming" / "Not open for
  claiming"); last fault = `fault_reason` ("None" / "Code N"). Radio card: every field of `get_radio_state` with a
  translated label (no LoRaWAN/P2P "kind": the radio state has no such field). Sensors: the Manager's scaling
  (voltage ×50, temperature ×100, humidity ×2, pressure ×10, altitude ×10, illuminance /2, input voltages mV).
- Commands: the destructive set and the consequence texts are those of `hwio sticker command` (plan 0041); Buzzer
  sends melody 1 once (the CLI default); Reset counters resets all four counters (as the CLI and the Manager).
  Results inline per command. A running command makes the tab busy (closing asks, `ConfirmDialog` of the shell).
- No new icons: NFC uses `device`, Info `info`, Commands `batch`.
- "Run checks" of the no-reader empty state opens the diagnostic report view (it runs the environment checks incl.
  the PC/SC check); the Troubleshooting wizard has no NFC topic.
- Settings → STICKER is shown in every mode (Basic): the key file is needed by every STICKER user; plan 0045 has no
  row for it.
- Texts with counts avoid `%n` plurals ("Devices in the key file: 2") because English plural forms live in
  `i18n/hwio_en.ts`, which this step must not change.

**Open questions (not decided; nothing implemented for them)**

1. Device bar of a STICKER tab: it shows the reader and the STICKER state; there is no action (no Connect/Disconnect,
   no "Choose another device", no Advanced popover). Going back to the picker is only possible with a new tab. Which
   actions should the bar have?
2. Ctrl+1…9: the page shortcuts number all per-tab pages in registry order, so in a STICKER tab Info and Commands are
   Ctrl+3 / Ctrl+4 (Ctrl+1/2 do nothing there). Renumber per transport?
3. Cancel in the reboot window closes the `StickerSession` (the only cancel the backend offers);
   `StickerSession::close()` waits up to 5 s on the GUI thread for the running operation before it stops the worker,
   so the window is unresponsive for that time (measured 5.0 s with the fake STICKER in
   `StickerGuiTest.CancelInTheRebootWindowClosesTheSession`). A non-blocking cancel needs a backend change (plan
   0041), not done here.
4. A STICKER tab whose session was handed to another tab (another STICKER was placed) does not read the reader again
   by itself; its STICKER comes back to it when the holder tab reads it. When the holder tab is closed meanwhile,
   nothing watches the reader until [Read again] on the Info page (opens a new session) or a new NFC tab. Same after
   Cancel (state Stopped). Is that enough, or should such a tab watch the reader itself?

**Step 5 (2026-12-01, second implementation agent)**

- `viewmodels/sticker_config_view_model.*` — `StickerConfigViewModel` (page `sticker-config`, "Configuration",
  icon `settings`, order 62): one `StickerConfigSectionModel` per section (roles `value`, `readValue`, `changed`,
  `valid`, `error`, plus `key`, `label`, `editor`, `options`, `unit`, `hint`, `secret`, `revealed`) and
  `StickerAlarmListModel` (rules 0..15; a read rule deleted in the form stays listed as "deleted"). The form keeps the
  read and the working `ConfigValues`; a typed number / hex text is kept as typed and validated with
  `sticker::parseSettingValue` (own translated error texts, so a typed key is never echoed). "Save to device" =
  `StickerClient::setParam(changes, save=true)` with only the changed NFC-writable fields; the meter is
  `splitSetParam(...).size()` ("NFC messages to write: N"); the tab is busy while saving (Cancel = the non-blocking
  cancel). The form is read automatically on `ready` / `resumed` when there is none yet, and on `restarted` only when
  nothing is unsaved. Texts: `viewmodels/sticker_config_texts.*` (setting labels, units, enum values, registry
  channel and sensor-type labels, alarm conditions — the schema / registry texts are English only).
- Guard (ADR-0456): "Read from device" and "Revert to read values" ask (`discardConfirmationNeeded`, `ConfirmDialog`
  Discard / Stay) when there are form changes or the alarm wizard is open; leaving the Configuration page asks only
  for form changes (`DeviceTabViewModel::setCurrentPage` → `guardPageLeave`; moving to / from the wizard view never
  asks); closing the tab asks through `AppViewModel::discardConfirmationNeeded` / `discardAndCloseTab` (Main.qml);
  Discard cancels the alarm wizard and reverts the form.
- Alarm wizard: `wizard/sticker_alarm_wizard.*` (`WizardId::StickerAlarm`, "sticker-alarm"), steps Sensor → Value →
  Condition, each an `Embedded` step with a control in `qml/sticker/config/` (`AlarmSensorStep.qml`,
  `AlarmValueStep.qml`, `AlarmConditionStep.qml`). `WizardLauncher::start(wizardId, tabIndex, arguments)` and the new
  `Wizard::prepare(arguments, tab)` (default: accepts no arguments) — `{"mode":"add"}` takes the first free rule
  (refused when 16 are used), `{"mode":"edit","index":N}` an occupied rule; anything else is refused before the view
  opens. Finish writes the rule into the form (`setAlarm`), Cancel changes nothing.
- Backend additions in `libs/sticker` (not listed by this plan): `formats/alarm_rules.*` (the 18-byte rule codec,
  shape checks, duplicates, rule targets per slot, stale rules, the history record size and coverage — ports of the
  Manager's `alarm_rule_v2.dart`, `alarm_targets.dart`, `history_coverage.dart` with their test vectors) and the
  alarm columns of the registry in `formats/history.*` (`ChannelKind`, `momentary`, `alarmWatchdog`).
- QML: `qml/sticker/ConfigPage.qml` (sections, History recorded values + coverage, Alarms list with Add / Edit /
  enable / Delete via `ConfirmDialog`, pinned action bar), `qml/sticker/config/ConfigSection.qml` (generic rows).
- Tests: `StickerGuiTest.Config*`, `AlarmWizard*`, `AnOpenAlarmWizardCountsAsUnsavedChanges`,
  `StickerConfigSections.EverySettingHasOnePlace`, `AlarmRules.*` / `HistoryCoverage.*` (libs/sticker);
  `tst_sticker.qml` `test_configValidationAndUnsavedGuard`, `test_alarmWizard`, `test_footersFitAt960x600`
  (English only). `tst_gui.cpp` `resetTabs` discards unsaved configuration changes before closing tabs.
- The Cancel of the reboot window and of a save is non-blocking now (plan 0041 note "2026-12-01: non-blocking
  cancel"); open question 3 above is resolved.

Small choices (following the Manager or existing patterns): the Manager's alarm editor is one form; its three parts
(sensor slot, measured value, condition) are the three wizard steps. Section rows: LoRaWAN = radio mode, region,
sub-band, network, DevEUI, activation, ADR, data rate, link check (Manager order); Keys = JoinEUI, DevAddr and the
four session / root keys (only the four `secret` keys are masked); `calibration` is in Measurement & reporting;
`sensorN_type` is a choice of the registry types. Not in the form: the five root identity fields (not on the wire),
`vendor_reset_allow` and `p2p_*` (not writable over NFC); `history_channels` is the History checklist (max 24
values), `alarm_0..15` the alarm list. Not done (Manager features beyond the plan text): hiding fields the firmware
ignores (config_visibility.dart), "sensor switched off" warnings on alarms, gating the coverage estimate by
capabilities. The coverage text uses unit abbreviations ("about 3 mo") and the alarm wizard's last button is "Add
alarm" / "Apply changes" (no `%n` plurals until step 6). An enum value without a translation shows the schema name
(EU868, DR3).

Open questions of step 5 (not decided; nothing implemented for them):

5. "Another STICKER placed on the reader" (ADR-0456 guard case): with the routing of steps 1–4 another STICKER
   always goes to its own tab and the form of this tab is never replaced, so there is nothing to discard and no
   question is asked. Should the tab still ask (and what would Stay do with the other STICKER)?
6. ~~Quit, switching device tabs and opening Settings do not ask about unsaved configuration changes (not in the
   plan's guard list; the form is kept while the app runs). Should quitting ask?~~ Decided 2026-12-01: ask on quit
   only (amendment point 8), built.

**Amendment points 5-7 (2026-12-01, third implementation agent; ADR-0459)**

- [x] 5. Device bar of the NFC STICKER tab: [Read again] (`StickerTabViewModel::readAgain`, enabled by the new
  `canReadAgain`, disabled while the tab is busy) and [Choose another device]
  (`DeviceTabViewModel::chooseAnotherDevice`: with unsaved configuration changes or an open alarm wizard it emits
  `chooseAnotherConfirmationNeeded`, the device bar's `ConfirmDialog` Discard / Stay →
  `discardAndChooseAnotherDevice`); no Connect / Disconnect. Open question 1 above is resolved.
- [x] 6. Page shortcuts are positional: the shell registers `page.1` … `page.N` (Ctrl+1 … Ctrl+N, N = the number of
  per-tab pages, at most 9); `AppViewModel::showPageNumber(n)` shows `DeviceTabViewModel::pageAt(n)` - the Nth page
  the tab shows (`pageAvailable`, registry order); the rail hint is `page.<pageNumber(pageId)>`. In a STICKER tab
  Ctrl+1 = Info, Ctrl+2 = Commands, Ctrl+3 = Configuration; CHESTER tabs unchanged (Console, Flash). The F1
  overlay shows one row "Ctrl+1, Ctrl+2, … — Show the page at this position in the rail" (mechanical choice: the
  descriptions of the positional entries are equal, so the overlay merges them). Open question 2 is resolved.
- [x] 7. Automatic re-read: while a tab has its STICKER but no session (Absent after a hand-off, Stopped after
  Cancel or an error) it watches its reader with its own `NfcService` reference (the session's reference is handed
  over, so the snapshot stays); it is armed only after the reader was seen without a tag (the STICKER still lying
  there after Cancel, or the other STICKER after a hand-off, is not read), waits for a cancelled session's worker,
  and does not start when another tab holds a session on the reader (`Hooks::readerBusy` =
  `tabUsingNfcReader`: that tab reads the tag itself and its operation is never interrupted). A failed automatic
  open is only logged; a tag lost again during the read leaves the tab Absent. Open question 4 is resolved.
- Tests: `StickerGuiTest.DeviceBarReadAgainAndChooseAnotherDeviceThroughTheGuard`,
  `ChooseAnotherDeviceWithoutChangesGoesBackAtOnce`, `PageShortcutsNumberThePagesTheTabShows` (Ctrl+1 = Info in a
  STICKER tab, CHESTER unchanged), `AutomaticReReadAfterCancel`, `AutomaticReReadAfterHandOff`; `tst_sticker.qml`
  `test_deviceBarActions`, `test_pageShortcuts`, `test_updateOverJLinkLink` (plan 0058 C4). Changed expectation:
  `ShellShortcuts.TheShellMapHasNoDuplicates` (`page.1` … instead of `page.console` …).
- Known behaviour (not decided, reported): a watching tab and a visible NFC picker of a choosing tab on the same
  reader react to the same placement; whichever reads first wins (the other sees the reader in use). A STICKER read
  by a watching tab that is not its own goes to its tab or a new tab, as the routing of steps 1-4 already did for
  a tab holding a session.

**Amendment point 8 and step 8 (2026-12-01, fourth implementation agent)**

- [x] 8. Quit with unsaved changes: `AppViewModel::canQuit()` asks after the busy check
  (`quitDiscardConfirmationNeeded(text)`; the text is the tab's `unsavedChangesText()`, or "Several STICKER tabs
  have configuration changes that are not saved. Discard them?" when more than one tab has changes);
  `discardChangesAndQuit()` calls `discardUnsavedChanges()` on every tab and then quits through `canQuit()` (a busy
  page still asks). `checkQuit()` - the quit after [Cancel and quit] or after a J-Link firmware update - asks the same
  question before it quits, so a cancelled save never loses the form silently; Stay leaves nothing pending.
  `Main.qml`: `ConfirmDialog` `quitDiscardDialog` ("Quit HARDWARIO Monitor?", Discard / Stay - existing texts);
  `onQuitRequested` moved into its own `Connections` (`quitRequestedConnection`) so that the Qt Quick test can check
  Discard without `Qt.quit()` ending the run. One new translatable string (the several-tabs text, English only).
  The quit question does not switch to the tab with the changes (not decided; reported). The POSIX quit signals
  (`QuitSignals`, SIGTERM / SIGINT / SIGHUP) close the window like the user, so they ask too - as they already did
  for a busy page. Tests: `StickerGuiTest.QuitAsksAboutUnsavedConfigurationChanges`,
  `CancelAndQuitStillAsksAboutUnsavedChanges`; `tst_sticker.qml` `test_quitWithUnsavedChanges`.
- [x] Step 8 (docs): `docs/<lang>/sticker-nfc.md` "In the desktop app" (Connect via NFC, the STICKER tab and its
  device bar, Info, Commands, Configuration with the alarm guide and Save to device, the unsaved-changes question,
  the unknown-device view), the key file in Settings › STICKER, "Lift the STICKER and place it back" in the app; the
  intro now says what is in the app and what only on the command line (history, 1-Wire, LoRaWAN keys, key changes).
  English written from the QML and the ViewModels; cs / de / pl / sk translated by translation agents with the same
  anchors (they kept each language file's existing convention for UI labels: cs / pl new sections use translated
  labels, de / sk English labels with a translation in parentheses). No screenshots (they need the user's review).
  `docs/en/cli.md`: the `hwio sticker template …` / `batch scan` commands and the `--out` options of plan 0041 were
  missing and were added.

**Existing tests changed** (expectations only, no test disabled): the page and section lists of
`AppViewModelTest.PagesAndGlobalPages`, `AppViewModelTest.PageModelUpdatesTitlesOnly`,
`DeviceTabTest.PageViewModelsInRegistryOrder`, `SettingsTest.SectionsInRegistryOrder`, `SettingsTest.SectionsPerMode`
and `tst_settings.qml` now include the STICKER pages and the STICKER section.

**Translations and docs (2026-12-02)** — `update_translations` found 832 new entries per language (plans 0042, 0043,
0058 together); all translated in cs / de / pl / sk (`check_translations`: 0 unfinished, catalogs fresh;
`translation_lint.py` clean). The confirmation word of "Erase everything (factory-blank)" is translated (smazat /
löschen / wymazać / vymazať, user decision 2026-12-01). `i18n/GLOSSARY.md` has rows for the new STICKER terms
(template, Scan many, 1-Wire slot, vendor reset, factory-blank, wake window, …). Docs: `sticker-nfc.md` describes the
Tools page, the STICKER templates page and configuration Export / Import in five languages, its intro no longer says
history / 1-Wire / LoRaWAN keys / key changes are command-line only; the STICKER pages and their `index.md` entries
say "Available from HARDWARIO Monitor 2.1"; the UI labels named by the cs / de / pl / sk docs are the catalogs'
texts. `tst_sticker.qml` `test_footersFitAt960x600` runs in English and Czech. No `%n` plurals were introduced
(counts are worded as "Count: %1"-style phrases). Screenshots are open.
