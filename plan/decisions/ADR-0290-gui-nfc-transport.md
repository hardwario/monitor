# ADR-0290 — GUI: NFC as the third transport; STICKER device tab with its own pages

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Decision

- The chooser becomes "Connect via J-Link | Bluetooth | NFC" (ADR-0081 extended; `ui/lastTransport` gains `nfc`).
  The NFC view lists PC/SC readers and the tag state; placing a STICKER opens (or focuses) a device tab for its serial.
- A STICKER tab has the pages Info, Commands, Configuration and Tools (history, 1-Wire, LoRaWAN keys, templates and
  batch, vendor changes, debug tools) instead of Console and Flash; the page registry (ADR-0059) filters pages by
  transport / profile.
- The key CSV is chosen in Settings → STICKER (path remembered) and from the unknown-device view in the tab.
- All texts translatable (ADR-0027) in en, cs, de, pl, sk; destructive commands use `ConfirmDialog`; unsaved
  configuration changes are guarded.

## Consequences

- `DeviceTabViewModel::transport` gets a third value; ViewModels for the new pages live in `app/gui`; no protocol
  logic in QML.
