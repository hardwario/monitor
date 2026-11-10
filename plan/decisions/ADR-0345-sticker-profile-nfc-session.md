# ADR-0345 — STICKER device profile with an NFC block; `NfcKey` session identity; `StickerSession`

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Context

Profiles are compiled-in data (ADR-0032) with J-Link targets and an optional BLE block (ADR-0089). STICKER has no
J-Link use in Monitor (for now) and talks only over NFC. Sessions are keyed by `SessionKey = variant<ProbeKey, BleKey>`.

## Decision

- `DeviceProfile` gains `std::optional<NfcProfile> nfc` (tag family ST25DV, accepted `config_version`s,
  reply timeouts per command class, session limits 120 s / 3 s idle, reboot wait 130 s, docs URL). The STICKER profile
  has no targets; code that iterates targets handles an empty span.
- `SessionKey` gains `NfcKey{readerName, serial}`; a tag is identified by the serial from `get_basic_info`
  (the tag UID is logged, not used as identity). NFC sessions count toward `SessionRegistry::maxSessions`.
- `libs/device` gets `StickerSession` (QObject facade, non-blocking open, ADR-0053) on top of the reader worker of
  ADR-0341; it is not a `ConsoleSession` (no text console). All STICKER logic (mailbox exchange, counters, paging,
  retries, reboot window) is in `libs/sticker`, UI-independent and headless-testable.

## Consequences

- New device types on NFC add a profile, not scattered code. `NfcKey` must be handled by every `std::visit` over
  `SessionKey` (MCP addressing, GUI tabs, locks).
