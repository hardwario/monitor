# 0043 — STICKER over NFC: GUI tools (templates and batch, history, 1-Wire, LoRaWAN keys, vendor changes, debug)

- **Status:** In progress (steps 1–9 implemented 2026-12-01; approved 2026-11-06 by Matej Strnad)
- **Milestone:** release **2.1**, not 2.0.0 (user decision 2026-12-01: "it will be part of 2.1"); STICKER NFC (plan 3 of 3, ADR-0349)
- **Author:** Matej Strnad (with Claude), 2026-11-06
- **Related ADRs:** ADR-0340–ADR-0351
- **Amendment 2026-12-01 — Approved (Matej Strnad, 2026-12-01):** the five open points of 2026-11-24 decided
  (ADR-0457); debug tools in Expert mode (ADR-0455). See [Amendment 2026-12-01](#amendment-2026-12-01).
- **Depends on:** [0041](0041-sticker-nfc-backend-cli.md), [0042](0042-sticker-nfc-gui-core.md)
- **Amendment 2026-11-24:** screens are pages or views, never modal dialogs (plan
  [0052](0052-views-instead-of-dialogs.md), ADR-0386, ADR-0387); see "Views, not dialogs" under User experience. This
  applies an existing rule and needs no new ADR; the open UX questions it raises are listed under Risks and open
  points.

## Context

The remaining HARDWARIO Manager STICKER features, chosen by the user for the first version: templates and batch,
history, 1-Wire slots, LoRaWAN keys, vendor changes, debug tools. All backend operations and file formats exist after
0041; this plan is GUI only. Manager references: `screens/sticker_templates_screen.dart`,
`sticker_template_edit_screen.dart`, `sticker_batch_config_screen.dart`, `sticker_history_screen.dart`,
`sticker_w1_slots_screen.dart`, `sticker_lrw_keys_screen.dart`, `sticker_vendor_changes_menu_screen.dart`,
`sticker_vendor_reset_screen.dart`, `sticker_debug_tools_menu_screen.dart`, `sticker_nfc_console_screen.dart`,
`sticker_unclaim_screen.dart`, `sticker_write_claim_code_screen.dart`.

## Goals / Non-goals

**Goals** — a **Tools** page in the STICKER tab and a global **STICKER templates** area:
1. **Templates**: list (folder from settings), new from device / from current form / manual / from hex; edit values;
   rename; delete; export as file or hex (copy); apply to the tag on the reader (read → review diff → write);
   migration notice for pre-2.0 templates (ADR-0350).
2. **Batch**: "Scan many" mode — every STICKER placed on the reader is read (config + info), listed once per serial
   (re-scan refreshes), optional "apply template to each" with per-device result; "Export all" to JSON or CSV. Session
   only, bounded to 1000 devices.
3. **Configuration files**: export / import of one device's config (Manager format) from the Configuration page bar.
4. **History**: page through `req_history_page` with progress and Cancel; summary card, per-quantity charts
   (QtQuick Shapes/Canvas — no QtCharts, ADR-0002 licence), table newest first (row cap 4000); export CSV.
5. **1-Wire slots**: read 4 slot ROMs + scan; assign / clear / swap; write as one `set_param` with save; unsaved guard.
6. **LoRaWAN keys**: read the keys of the tag (masked, reveal per field), collect several devices in a session list,
   export JSON / CSV / text, copy to clipboard; "Clear list".
7. **Vendor changes**: "Change secret key" (owner channel) and "Vendor reset" (vendor token): explain, confirm,
   progress; the key-file write happens first (ADR-0344) and the result says which key is now valid.
8. **Debug tools** (visible only with Settings → STICKER → Advanced tools): raw NFC console (hex frames, lock commands
   refused with an explanation, history 1000 lines); "Re-arm claim" and "Write claim code" (`claim_active`).

**Non-goals:** ATELOS claim / unclaim with ownership release, QR, offline config, Saved-Stickers management beyond the
key CSV (tags, change log).

## User experience

Text and layout follow 0042 (cards, `ConfirmDialog`, `ErrorPanel`). Notable texts:
- Vendor reset confirm: "A new secret key is created and saved to KEYFILE before it is sent. The old key stops
  working. Keep the key file safe — without it the STICKER cannot be configured over NFC."
- Key file not writable: "The new key could not be saved to the key file, so nothing was sent to the STICKER."
- Raw console refusal: "Lock commands are blocked: they make the tag read-only for ever."

### Views, not dialogs (*added 2026-11-24*)

Plan 0052 (ADR-0386, ADR-0387) applies to every screen of this plan:
- The **template editor** (including its **diff review** before "apply to the tag"), the **batch** scan list, the
  **history** download and charts, the **1-Wire slots**, **LoRaWAN keys**, **vendor changes** and the **debug tools**
  (raw NFC console, re-arm claim, write claim code) are **pages** (of the STICKER tab's Tools page or of the global
  STICKER templates area) or **content views** in the page area in the sense of ADR-0387 (header with title and
  × Close / Back, scrolling content, pinned footer, `ViewFrame.qml`) — **never modal dialogs**.
- Which of them is a page and which a content view is not decided yet (open points 1, 2 and 4 under Risks); nothing here makes any of
  them a `Popup` / `Dialog`.
- Yes/no **confirmations stay `ConfirmDialog`** (small modal over the view that asked) wherever this plan asks for a
  confirmation or a guard (e.g. vendor reset, change secret key, the 1-Wire unsaved guard). This amendment adds no
  new confirmations.
- Native file dialogs (template / config / CSV import and export) stay native (ADR-0387).
- No new decision: this only applies plan 0052's rule. Where 0052's rules leave a real UX choice open, it is listed as
  an open point, not decided here.

## CLI

None (0041).

## Design

ViewModels in `app/gui/src/viewmodels/sticker/`: `templates_view_model` (+ `TemplateListModel`),
`batch_view_model` (+ `BatchDeviceListModel`, bounded 1000), `history_view_model` (+ `HistoryTableModel`,
`HistorySeriesModel`), `w1_slots_view_model`, `lrw_keys_view_model`, `vendor_changes_view_model`,
`nfc_console_view_model`. QML in `qml/sticker/tools/`. All operations call `StickerSession`/`libs/sticker` from 0041.
Settings: `sticker/templatesDir`. Charts drawn with QtQuick `Shapes` (no new module).

## Decisions requiring user confirmation

| Question | Options | Decision (by user) | ADR |
|---|---|---|---|
| Features in scope | — | Templates + batch, history/W1/LRW keys, vendor changes, debug tools | ADR-0340 |
| Charts | QtQuick Shapes / Qt Graphs | QtQuick Shapes | — |
| Batch list | session only, ≤ 1000 / persisted | Session only, ≤ 1000 | — |
| Templates area | global / per tab | Global | ADR-0350 |

## Implementation steps

- [x] 1. Tools page shell + Settings advanced toggle wiring. *(2026-12-01: Expert mode, no toggle — ADR-0455.)*
- [x] 2. Templates (list, editor reusing the 0042 config form, apply with diff review, import/export, migration notice).
      *2026-11-24:* editor and diff review are a page or content view (plan 0052), not a dialog; the editor's alarm
      section uses the 0042 alarm wizard (ADR-0411; where it runs outside a device tab is open point 5).
- [x] 3. Batch scan + export.
- [x] 4. Config file export/import in the Configuration bar.
- [x] 5. History page + CSV export.
- [x] 6. 1-Wire slots.
- [x] 7. LoRaWAN keys.
- [x] 8. Vendor changes.
- [x] 9. Debug tools (console, re-arm claim, write claim code).
- [ ] 10. Translations, Qt Quick tests, docs, screenshots. *Translations and docs done 2026-12-02; screenshots open.*

## Tests and verification

- ViewModel unit tests on fake scenarios (template apply diff, batch dedupe, history paging/cancel, vendor reset with a
  read-only key file → nothing sent).
- Qt Quick tests for confirmations and guards; qmllint, clang-tidy, ASan/TSan, translations.
- *Added 2026-11-24:* Qt Quick tests check that no tool screen is a `Popup` / `Dialog` (only `ConfirmDialog` and native
  file dialogs), and the behaviour on a tab switch during batch scan / history download as decided for open point 1.
- Manual on Linux with ACR1552 and two STICKERs: batch of 2, template apply, history export opened in a spreadsheet,
  change key and read again with the updated CSV.

## Risks and open points

- Vendor reset without a reply leaves the outcome unknown; the UI must guide "read device info" and rely on the CSV
  keeping both keys (ADR-0344).
- History of 4000 records at ~4 s per page worst case: show progress and allow Cancel.

### Open points added 2026-11-24 (views instead of dialogs; for the user, not decided)

1. **Long operations vs. ADR-0387 tab switching.** ADR-0387 content views are one at a time app-wide and close on a
   tab switch unless they run an operation. Batch scan (until stopped), history download (minutes) and a template
   editor with unsaved edits would be closed or would block other content views. Options: make them **pages** of the
   Tools page / templates area (they keep their state per tab like any page) or **content views** with "runs an
   operation" covering scan / download / unsaved edits.
2. **Template apply diff review**: a step of the template page/view, or a wizard (ADR-0386, one per tab) "Apply
   template" with steps choose → read device → review diff → write.
3. **Short text prompts** (rename template, new template from hex, write claim code token) and the **vendor-change
   progress** (change secret key / vendor reset, up to the 130 s reboot window): ADR-0387 does not cover small input
   prompts. Options: inline fields in the page / a content view / a wizard for the vendor changes (explain → confirm →
   progress → result, like the Manager screens).
4. The **global STICKER templates area**: a global page (like Settings) or a content view over the current tab.
5. **Alarm wizard in the template editor**: the editor reuses the 0042 form, whose alarm editor is a per-tab wizard
   view (ADR-0411). In the global templates area there is no device tab; options: the global wizard instance
   (ADR-0386: one global wizard at a time) or the template editor lives in a tab.

## Amendment 2026-12-01

- **Status:** Approved (2026-12-01, Matej Strnad). ADR-0457, ADR-0455 (Accepted). The open points 1–5 of 2026-11-24 are
  closed.

1. **Tools are pages (open point 1).** The STICKER tab's Tools page lists the tools; batch, history, 1-Wire slots,
   LoRaWAN keys, vendor changes and (Expert mode) the debug tools are its sub-pages with Back. State is kept per tab; a
   running batch scan or history download continues over a tab switch. No ADR-0387 content view.
2. **Apply template (open point 2)** is a wizard view of the STICKER tab, id `sticker-apply-template`: choose
   template → read the device → review the differences → write → result; progress and Cancel.
3. **Vendor changes (open point 3)** are two wizard views of the tab, ids `sticker-change-key` and
   `sticker-vendor-reset`: explain → confirm → progress → result (which key is valid now; `sticker.outcome_unknown`
   guides to "read device info"). Their confirm step replaces the `ConfirmDialog` named under "Views, not dialogs".
   Short text inputs (rename template, new template from hex, claim code token) are **inline fields**.
4. **Templates area (open point 4)** is a **global page** "STICKER templates" (like Settings), reachable without a
   device; setting `sticker/templatesDir`.
5. **Alarm wizard in the template editor (open point 5):** the global wizard instance (ADR-0386) runs the alarm wizard
   of plan 0042 (ADR-0411, ADR-0456) on the template's form.
6. **Debug tools (ADR-0455):** goal 8 and step 1 read "visible only in Expert mode"; there is no Settings toggle to
   wire.
7. **Tests added:** a tab switch during a batch scan and during a history download keeps the operation and the page
   state; the three wizards (steps, Cancel, a read-only key file → nothing sent, outcome unknown); debug tools hidden
   in Basic and Advanced mode; inline rename / hex / token validation.
8. **Global wizards and the tabs' wizards (decided 2026-12-01, "Allow, except setup"):** only the first-run setup
   wizard blocks the wizards of the device tabs (its existing refusal text, ADR-0391). A template's alarm wizard on the
   global page (or another non-setup global wizard) does not block them. This refines how ADR-0386's "one global
   wizard" is used here; `WizardLauncher` refuses per-tab wizards only while the setup wizard is open.
9. **Channels in a template (decided 2026-12-01, "All channels"):** the template editor offers every alarm and history
   channel, also the 1-Wire ones, not only the built-in sensors. A template names a 1-Wire channel by its slot and,
   for an alarm, the sensor type the rule is written for (the alarm rule carries it); a history entry is the slot and
   the channel. When a STICKER refuses such a template (e.g. an alarm on a slot without that sensor), the Apply
   template wizard shows the device's error and names the refused setting.
10. **Batch Stop with another STICKER on the reader (decided 2026-12-01, "Yes, keep"):** the tab stays "Not on the
    reader" until its own STICKER is placed back (automatic re-read, ADR-0459) or "Read again"; other STICKERs open
    their own tab. No code change.

## Implementation notes (2026-12-01)

Steps 1–5 (with their ViewModel unit tests and Qt Quick tests) by the implementation agent. Steps 6–10 are not
done; every new user-visible string is marked translatable in English only (`update_translations` was not run, so
`check_translations` reports stale catalogs until step 10).

**What was built**

- Shell (ADR-0457 point 5, "a global page like Settings"): `DeviceTabListModel` keeps the open **global rows**
  (Settings and every other global page, ≤ 4) after the device tabs; `AppViewModel::globalPage()` is the current row's
  page id, `openGlobalPage(id)` opens a row like Settings, `closeGlobal(id)` closes it; `Main.qml` loads each open
  global page (Settings keeps its own loader); the tab bar shows the page's icon (`PageListModel::icon`). The rail
  shows the global pages as before (registry `global = true`).
- Step 1: `viewmodels/sticker/sticker_tools_view_model.*` (page `sticker-tools`, "Tools", icon `more`, order 63,
  transport `nfc`) with `qml/sticker/tools/ToolsPage.qml`: the tool list; "Scan many" and "History" are sub-pages
  with Back (`currentTool`; both stay instantiated, their view models are children of the Tools view model, so state
  survives page and tab switches); "Apply template" starts the wizard; "Debug tools" is listed only in Expert mode
  (leaving Expert mode closes it).
- Step 2: `sticker_templates_view_model.*` (global page `sticker-templates`, "STICKER templates", icon `copy`, order
  95; setting `sticker/templatesDir`, empty = `<AppData>/templates` as the CLI; row in Settings → STICKER too) with
  `TemplatesPage.qml` / `TemplateEditor.qml`; the editor is `StickerConfigViewModel` in **template mode**
  (`StickerConfigViewModel(parent, TemplateForm)`: only `templateSectionFields`, the stored template as "read"
  values, an emptied number / hex field leaves the template, alarm delete removes the rule, `templateValues()` =
  `curateTemplate`). The template's alarms: `StickerAlarmWizard` registered a second time as
  `sticker-template-alarm` (`WizardId::StickerTemplateAlarm`, `perTab = false`, the global wizard instance) on the
  editor's form; an open one counts as unsaved changes (ADR-0456). "Apply template": `wizard/sticker_apply_template_
  wizard.*` (`WizardId::StickerApplyTemplate`, per tab): Choose (Choice step) → Read → Review → Write → Result,
  embedded control `qml/sticker/tools/ApplyTemplateStep.qml`; the differences and the write are shared with the
  batch in `sticker/sticker_template_apply.*` (alarms of the device the template removes are listed as "Removed").
- Step 3: `sticker_batch_view_model.*` + `BatchTool.qml`. The scan reads with its own `StickerTabViewModel` (the
  "engine", the tab's services via the new `StickerTabViewModel::hooks()`), so STICKERs placed during the scan never
  open tabs; Start takes the tab's open session (`takeSession` / `adopt`), Stop gives it back when the tab's own
  STICKER is on the reader, else cancels the engine's session (non-blocking). The tab is busy while scanning.
- Step 4: `StickerConfigViewModel::exportToFile / importFromFile` (`ConfigPage.qml` bar: "Export…", "Import…",
  native file dialogs; the import's migration notes as a banner).
- Step 5: `sticker_history_view_model.*` (+ `StickerHistoryTableModel`, `StickerHistorySeriesModel`), `HistoryTool.qml`,
  `HistoryChart.qml` (`QtQuick.Shapes` `PathPolyline`; the module is already deployed, `HWIO_LINUX_QML_MODULES`).
- Tests: `app/gui/tests/viewmodels/sticker_tools_test.cpp` (12 tests) and `app/gui/tests/tst_sticker_tools.qml`.
- Backend: `WizardId::StickerTemplateAlarm`, `WizardId::StickerApplyTemplate` (`libs/core` error.h / json.cpp).

**Small choices (following existing patterns)**

- "New from a STICKER" / "from its configuration form" on the device-less global page use a chooser of the open
  STICKER tabs (default: the first STICKER tab). "Empty" opens the editor; an empty template cannot be saved (Manager).
- The template editor's Back with unsaved changes asks with `ConfirmDialog` Discard / Stay (the 0042 guard pattern).
- Apply template always writes with `save` (the STICKER restarts), as the Configuration page has only "Save to
  device" (plan 0042 decision); the review lists every template field (changed first); nothing changed → "Close".
- Config export writes the configuration **read** from the STICKER (not unsaved form edits); every export uses
  `allExportSections()` (never the LoRaWAN-only shape with keys). Import picks the entry as `hwio sticker config set
  --from` (the serial, else the only entry) and changes the form only.
- Batch reads basic info + `get_config` per STICKER (as `hwio sticker batch`; no `get_info`); an unknown STICKER is
  listed as "Not in the key file"; a full list (1000) stops adding rows.
- History Cancel stops between pages (the page in flight is dropped; the session is not stopped); times are local
  `yyyy-MM-dd HH:mm:ss` (relative "+N s" when the clock is not synchronised); charts are evenly sampled to ≤ 500
  points.
- The debug tools entry opens a sub-page with a placeholder text until step 9.
- In template mode the alarm wizard and the history checklist offer the built-in sensors only (a template carries no
  1-Wire sensor types); the Manager offers every channel there.

**Open questions of steps 1–5:** 1 (global wizard blocks the tabs' wizards) decided as amendment point 8, 2 (batch
Stop) as point 10, 4 (1-Wire channels in templates) as point 9, 5 (an import replacing a template silently) fixed:
the import asks with `ConfirmDialog` (Replace / Cancel). Still open:

3. A choosing tab's NFC picker does not see the batch engine's session (or the raw console's reader) as
   "In use (tab N)".

**Steps 6–9 and amendment points 8–9 (2026-12-01, the same implementation agent)**

- Step 6: `sticker/sticker_w1_slots_view_model.*` + `qml/sticker/tools/W1Tool.qml`: Read (get_param of
  `sensor1_rom..sensor4_rom`), Scan (`w1_scan`, ≤ 64 ROMs), assign a scanned ROM (it moves out of another slot),
  clear (all zero), swap neighbouring slots; "Save to device" = one `set_param` with save of the changed slots.
  Unsaved guard: Back, Read and closing the tab ask (`ConfirmDialog` Discard / Stay;
  `DeviceTabViewModel::unsavedChangesText` / `discardUnsavedChanges` now also ask the Tools page).
- Step 7: `sticker/sticker_lrw_keys_view_model.*` + `LrwKeysTool.qml`: "Read keys" (get_param of the lorawan fields
  5..12, as `hwio sticker lrw-keys`) adds the STICKER to the session list (≤ 100 STICKERs; a new read of a serial
  replaces it); the keys are masked until shown per field, only shown values reach QML; Export (`.csv` / `.txt` /
  JSON, `formats/lrw_keys.h`), Copy (text of all), "Clear list" (the byte buffers are overwritten). Never logged.
- Step 8: `wizard/sticker_key_change_wizard.*` (`WizardId::StickerChangeKey` "sticker-change-key",
  `WizardId::StickerVendorReset` "sticker-vendor-reset", embedded `KeyChangeStep.qml`): Explain → Confirm (the plan's
  text with the key file's name) → Progress ("Lift the STICKER and place it back." on AwaitingReplace, the reboot
  text) → Result (the key valid now: new / old / not known). Order as `hwio sticker set-key` / `vendor-reset`:
  `StickerKeyFile::stageNewSecret` (new) first — a failed write ends with the plan's text and nothing is sent; then the
  command; `sticker.rejected` / `sticker.device_error` roll the key file back; back online + `get_info` with the new key
  commits; anything else (`sticker.outcome_unknown`, no reply) keeps both keys and offers "Read device info". No Cancel
  while the command runs. A vendor reset without a vendor token in the key file stops at the Explain step.
- Step 9: `sticker/sticker_debug_tools_view_model.*` + `DebugTool.qml` (Expert mode only; replaces the placeholder):
  the raw console stops the tab's session (non-blocking) and runs its own `hw::pcsc::ReaderWorker` on the reader, as
  `hwio nfc console` (frames in hex, "cycle" with the reader's field-recovery method, the lock commands 0x22 / 0x28 /
  0x2A refused before anything is sent with the plan's text, ≤ 1000 lines); Close reads the STICKER again. "Re-arm
  claim" / "Write claim code" (`claim_active`; the code as an inline field, 32 hex digits) ask with `ConfirmDialog`
  (the STICKER restarts, anyone with the code can claim it — as the CLI's confirmation).
- Point 8: `WizardLauncher::refusal` refuses per-tab wizards only while the global wizard is `first-run-setup`.
- Point 9: in template mode `historyChannels()` offers every channel of every 1-Wire sensor type on each slot
  ("s1 · DS18B20 thermometer · Temperature"); the template alarm wizard's sensor step offers the built-in sensors and
  every (slot, 1-Wire type) pair (option value `slot | type << 8`), and the rule carries that type. The Apply template
  wizard names the setting a device error refers to ("The STICKER refused “Alarm 1”, …"). Test seam:
  `FakeStickerOptions::rejectUntypedW1Targets` (the fake refuses an alarm on a slot whose type differs, OUT_OF_RANGE
  with the field) — the real firmware's behaviour here is not verified.
- Small choices: the lock-command check is a copy of the CLI's `refusedConsoleCommand` (the CLI's helper lives in
  `app/cli`, which the GUI cannot link); the claim result shows the claim token the STICKER answers (not a key, as the
  CLI and the unknown-device view); key-change progress texts reuse `StickerTabViewModel::liftAndReplaceText()` /
  `rebootWaitText()`.

**Merge 2026-12-02** (into the branch with plan 0042's device bar, positional page shortcuts, automatic re-read
ADR-0459, quit guard, and plan 0058 Phase C). Conflicts (`app_view_model.h`, `app/gui/tests/CMakeLists.txt`) kept
both sides. Integration fixes:

- Reader hold (amendment point 10 with ADR-0459): a batch scan and the raw NFC console hold their reader
  (`DeviceTabViewModel::holdNfcReader`, `AppViewModel::nfcReaderHeld` / `refreshNfcWatches`); while held, no STICKER tab
  watches that reader (`StickerTabViewModel::Hooks::readerHeld`), so no tab reads (or logs a refused session) during
  the scan or the console. The hold ends when the scan's session has ended; the watch then starts unarmed, so the
  STICKER lying there is not read and the tab waits for its own STICKER to be placed again. The scan's engine never
  watches (`Hooks::watch = false`; from reading the code, after Stop it would read the next STICKER and keep the
  reader). The hold is per tool (a scan still ending and the raw console opening do not end each other's hold).
- [Choose another device] (plan 0042's device bar) drops the 1-Wire slots and the history read from the previous
  STICKER, as the configuration form does (from the code: the slots read from one STICKER could otherwise be saved to the next one).
- Tests: the scan and the raw console against the automatic re-read (also a second tab watching the reader), Tools
  as the fourth numbered page and the global "STICKER templates" page unnumbered (Ctrl+N from it shows the last device
  tab's page), quit and [Choose another device] asking about unsaved 1-Wire slots, and the template alarm wizard not
  blocking "Update over J-Link…" (the setup wizard still does).
- `tst_sticker_tools.qml`: `init()` removes the "Office" template a previous test saved (the templates test failed
  when it ran after the import test).

Open after the merge: quitting with unsaved edits in the global template editor (or its open alarm wizard) drops
them without asking — the quit guard covers device tabs only and no decision says whether it should ask; closing the
templates row keeps the editor's state. Open question 3 (the NFC picker does not show a reader held by a batch scan or
the raw console as "In use (tab N)") is unchanged.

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

**Verification 2026-12-02 (TSan):** the debug console reply line was a `QString` built on the console's reader worker
and handed to the GUI thread inside a queued functor (uninstrumented Qt hand-over, the race TSan reported for
`StickerSession`, plan 0041). It now goes through a `BoundedQueue` (`replyQueueCapacity` 4, DropOldest) and
`deliverReplies()` (queued by name); behaviour unchanged.
