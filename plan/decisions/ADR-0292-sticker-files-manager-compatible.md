# ADR-0292 — Templates, batch exports and config files are Manager-app compatible files (no QR)

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Decision

- Config export/import, templates and batch exports use the Manager app's file formats (`config_export.dart`,
  `config_file_importer.dart`, `csv_file_importer.dart`, batch JSON envelope / CSV, template hex) so files move
  between phone and desktop. QR codes are replaced by files and hex strings (copy/paste).
- Templates are stored as files in a user-chosen folder (default `<AppData>/templates`), not in settings. Bounded:
  ≤ 1000 templates, ≤ 64 KiB each. Templates never contain secret keys.
- Files from older firmware are migrated to the v2.0 settings with a list of what changed or was dropped
  (Manager `config_v2_migration.dart`), shown before writing.
- History export is CSV (Manager `history_csv.dart` columns).
