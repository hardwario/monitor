# ADR-0510 — NFC reader support in the GUI and CLI; ACR1581 Supported at once

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11, plan [0079](../features/0079-nfc-reader-capability-check.md) D4–D9 and the
  open points R3 and device bar). Touches decision N-5 of plan 0041's addition of 2026-11-24 (ACR1581); amends the
  `nfc.reader_unsupported` texts of plan 0041 and ADR-0346 (CLI `hwio nfc`).

## Context

The support state of ADR-0509 must be visible where a reader is chosen, and the CLI must expose and reset it. The
ACR1581 exchanged frames on the bench on 2026-11-23 but has not had its HIL run.

## Decision

- GUI (Choose device › NFC): each reader row gets a second line: "Supported", "Supported (tested on this computer)",
  "Not supported: …" (warning colour, icon) or "Not verified yet: place a STICKER to test it." (D7). The row updates in
  place; no dialog.
- A Not-supported reader stays listed and selectable, is never preselected, starts no session; the error panel offers
  **Test again** for readers tested on this computer (D6).
- Known quirks (e.g. the ACR1581 RF off/on defect, ADR-0412) are not shown on the row; they stay in the docs reader
  list (R3). The support state is not shown in a STICKER tab's device bar.
- `nfc.reader_unsupported` gives the cause from the reason and points to the docs reader list instead of naming only
  the ACR1552 (D8).
- CLI: `hwio nfc readers` gets a SUPPORT column and a `support` JSON object; it tests only with `--test`; `--forget
  [--all]` clears remembered results (D5, D9). MCP `nfc_list_readers` returns the same `support` object.
- ACR1581 shows **Supported** at once; its `verified` (HIL) flag stays false and N-5 keeps governing the docs reader
  list (D4).

## Consequences

- "Supported" means "can talk ISO 15693", not "fully tested"; the difference is kept in the docs and the quirk table.
- The CLI and MCP outputs change shape (a new field); scripts that parse `hwio nfc readers` must tolerate it.
