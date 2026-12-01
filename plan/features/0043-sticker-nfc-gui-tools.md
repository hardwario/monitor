# 0043 — STICKER over NFC: GUI tools (templates and batch, history, 1-Wire, LoRaWAN keys, vendor changes, debug)

- **Status:** In progress (steps 1–5 implemented 2026-12-01; approved 2026-11-06 by Matej Strnad)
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
- [ ] 6. 1-Wire slots.
- [ ] 7. LoRaWAN keys.
- [ ] 8. Vendor changes.
- [ ] 9. Debug tools (console, re-arm claim, write claim code).
- [ ] 10. Translations, Qt Quick tests, docs, screenshots.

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

**Open questions (not decided; nothing implemented beyond the above)**

1. `WizardLauncher` refuses every per-tab wizard while **any** global wizard is open (ADR-0391's rule for the setup
   wizard) and shows the setup-wizard toast. While a template's alarm wizard runs on the global instance, per-tab
   wizards (e.g. a tab's alarm wizard, Apply template) are refused with that text. Narrow the rule to the setup
   wizard?
2. Batch vs. the automatic re-read of ADR-0459 (implemented in parallel): while the batch engine holds the reader the
   tab has no session; a re-read started by the tab would be refused (`nfc.reader_in_use`). After Stop with another
   STICKER on the reader the tab stays "Not on the reader" until "Read again".
3. A choosing tab's NFC picker does not see the batch engine's session as "In use (tab N)".
4. Template editor: alarm and history-channel choices for 1-Wire slots (see above) — offer every registry type?
5. Template import of a file whose name exists replaces that template (`TemplateStore::importFile` semantics).
