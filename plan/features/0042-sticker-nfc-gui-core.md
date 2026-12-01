# 0042 — STICKER over NFC: GUI core (NFC transport, STICKER tab, Info, Commands, Configuration)

- **Status:** Approved (2026-11-06 by Matej Strnad)
- **Milestone:** release **2.1**, not 2.0.0 (user decision 2026-12-01: "it will be part of 2.1"); STICKER NFC (plan 2 of 3, ADR-0349)
- **Author:** Matej Strnad (with Claude), 2026-11-06
- **Related ADRs:** ADR-0340–ADR-0351; ADR-0003, ADR-0027, ADR-0043, ADR-0049, ADR-0059, ADR-0061, ADR-0081,
  ADR-0172, ADR-0228; *added 2026-11-24:* ADR-0386, ADR-0387 (plan 0052, views instead of dialogs), ADR-0067 (wizard
  engine), ADR-0411 (alarm editor is a wizard view)
- **Amendment 2026-11-24:** the alarm add/edit screen is a wizard view, not a dialog (user decision 2026-11-23,
  ADR-0411); all other screens of this plan follow plan 0052 (content in the page area, only `ConfirmDialog`
  confirmations stay modal). Amended passages are marked "2026-11-24".
- **Amendment 2026-12-01 — Approved (Matej Strnad, 2026-12-01):** debug tools in Expert mode instead of an "Advanced
  tools" toggle (ADR-0455); the alarm wizard's open points decided (ADR-0456). See [Amendment 2026-12-01](#amendment-2026-12-01).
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

- [ ] 1. `NfcService`, `NfcReaderListModel`, picker ViewModel; NFC segment in `ChooseDevicePage.qml`.
- [ ] 2. STICKER tab ViewModel + page filtering in `PageRegistry`; unknown-device view; Settings → STICKER section.
- [ ] 3. Info page.
- [ ] 4. Commands page with confirmations and reboot-window progress.
- [ ] 5. Configuration form model + sections + alarm dialog + action bar + unsaved guard.
      *Amended 2026-11-24 (ADR-0411):* "alarm dialog" → alarm **wizard** (wizard class with the Manager alarm-wizard
      steps, run in the tab's wizard view; ViewModel unit tests for its steps and validation).
- [ ] 6. Translations (en/cs/de/pl/sk), glossary update.
- [ ] 7. Qt Quick tests (fake NFC scenarios), ViewModel unit tests; screenshots for docs (LFS).
- [ ] 8. User docs: GUI part of "STICKER over NFC".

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
