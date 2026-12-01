# 0043 — STICKER over NFC: GUI tools (templates and batch, history, 1-Wire, LoRaWAN keys, vendor changes, debug)

- **Status:** Approved (2026-11-06 by Matej Strnad)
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

- [ ] 1. Tools page shell + Settings advanced toggle wiring.
- [ ] 2. Templates (list, editor reusing the 0042 config form, apply with diff review, import/export, migration notice).
      *2026-11-24:* editor and diff review are a page or content view (plan 0052), not a dialog; the editor's alarm
      section uses the 0042 alarm wizard (ADR-0411; where it runs outside a device tab is open point 5).
- [ ] 3. Batch scan + export.
- [ ] 4. Config file export/import in the Configuration bar.
- [ ] 5. History page + CSV export.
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
