# ADR-0459 — NFC STICKER tab: device-bar actions, automatic re-read; page shortcuts number the visible pages

- **Status:** Accepted
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01; plan [0042](../features/0042-sticker-nfc-gui-core.md), amendment 2026-12-01, points 5–7)

## Context

After steps 1–4 of plan 0042 three things were open: the NFC STICKER tab had no device-bar actions (the only way back
to the picker was a new tab); Ctrl+1–9 select pages by a fixed number per page type, so in a STICKER tab Info and
Commands were Ctrl+3 / Ctrl+4 and Ctrl+1 / Ctrl+2 did nothing; a tab whose reading was cancelled or whose STICKER had
moved to another tab did not watch the reader, although the plan's text says "place it back to continue".

## Options considered

- Device bar: (a) "Read again" + "Choose another device"; (b) "Read again" only; (c) none.
- Shortcuts: (a) Ctrl+N selects the Nth page the current tab shows; (b) fixed numbers per page type.
- Re-read: (a) automatic when the same serial is placed on the reader again; (b) manual "Read again" only.

## Decision

- The NFC STICKER tab's device bar offers **Read again** (re-reads the STICKER on the reader) and **Choose another
  device** (returns the tab to the Choose device page, as on other tabs; it goes through the unsaved-changes guard).
  There is no Connect / Disconnect: NFC has no lasting connection.
- **Ctrl+1–9 select the first to ninth page that the current tab shows** (in rail order). On tabs that show every page
  nothing changes.
- A STICKER tab **reads its STICKER automatically** when the same serial is placed on the reader again, also after a
  cancelled reading and after its session was handed to another tab. A running operation of another tab on that
  reader is not interrupted.

## Consequences

- The shortcut rule is app-wide and follows `PageRegistry::availableFor`; the shortcut hints in the rail show the new
  numbers.
- The tab watches the reader list (`NfcService`) for its serial while it has no session.
