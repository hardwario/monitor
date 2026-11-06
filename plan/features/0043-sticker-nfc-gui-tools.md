# 0043 — STICKER over NFC: GUI tools (templates and batch, history, 1-Wire, LoRaWAN keys, vendor changes, debug)

- **Status:** Approved (2026-11-06 by Matej Strnad)
- **Milestone:** STICKER NFC (plan 3 of 3, ADR-0291)
- **Author:** Matej Strnad (with Claude), 2026-11-06
- **Related ADRs:** ADR-0282–ADR-0293
- **Depends on:** [0041](0041-sticker-nfc-backend-cli.md), [0042](0042-sticker-nfc-gui-core.md)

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
   migration notice for pre-2.0 templates (ADR-0292).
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
   progress; the key-file write happens first (ADR-0286) and the result says which key is now valid.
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
| Features in scope | — | Templates + batch, history/W1/LRW keys, vendor changes, debug tools | ADR-0282 |
| Charts | QtQuick Shapes / Qt Graphs | QtQuick Shapes | — |
| Batch list | session only, ≤ 1000 / persisted | Session only, ≤ 1000 | — |
| Templates area | global / per tab | Global | ADR-0292 |

## Implementation steps

- [ ] 1. Tools page shell + Settings advanced toggle wiring.
- [ ] 2. Templates (list, editor reusing the 0042 config form, apply with diff review, import/export, migration notice).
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
- Manual on Linux with ACR1552 and two STICKERs: batch of 2, template apply, history export opened in a spreadsheet,
  change key and read again with the updated CSV.

## Risks and open points

- Vendor reset without a reply leaves the outcome unknown; the UI must guide "read device info" and rely on the CSV
  keeping both keys (ADR-0286).
- History of 4000 records at ~4 s per page worst case: show progress and allow Cancel.
