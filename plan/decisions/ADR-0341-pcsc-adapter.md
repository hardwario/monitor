# ADR-0341 — NFC readers through PC/SC: `libs/hw/pcsc`, runtime-loaded, ISO 15693 transparent exchange

- **Status:** Accepted (amended by ADR-0412, 2026-11-24: the RF-field cycle follows a per-reader field-recovery method; RF off/on only on readers verified for it — today the ACR1552 —, the ACR1581 and unknown readers ask the user to lift and re-place the STICKER)
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Context

The STICKER tag (ST25DV04K) is ISO 15693 / NFC Forum Type 5 and is driven with ST custom commands (0xAA–0xAE). The
reference reader is an ACS ACR1552 (USB CCID). PC/SC is the OS smart-card API on all three platforms: `winscard.dll`
(Windows), `PCSC.framework` (macOS), `libpcsclite.so.1` + `pcscd` + `libccid` (Linux).

## Options considered

1. Generic PC/SC: raw ISO 15693 frames through the PC/SC 2.02 Part 3 transparent exchange, with a small per-reader
   quirk table; the ACR1552 is the tested reference (chosen).
2. ACR1552-specific escape commands only; other readers rejected.
3. Link the PC/SC library at build time.

## Decision

- New adapter module `libs/hw/pcsc` (QtCore only). `IPcscApi` is a typed view of the PC/SC calls the adapter
  needs (`SCardEstablishContext`, `ListReaders`, `GetStatusChange`, `Connect`, `Transmit`, `Control`,
  `Disconnect`, `ReleaseContext`, `Cancel`), loaded at runtime from the OS library with our own declarations
  (pattern of ADR-0028; the only module allowed `reinterpret_cast` for it). A missing library or service is a normal
  error with a Doctor check, not a crash.
- `Iso15693Link` sends raw ISO 15693 frames: transparent session (start session, switch protocol to ISO 15693, transmit
  and receive data objects, end session). A `ReaderQuirks` table keyed by reader name selects variants (e.g. a
  reader-specific pseudo-APDU or RF-off command); unknown readers use the standard path and fail with
  `nfc.reader_unsupported` when it is not supported.
- Every reader has one owner worker thread (`std::jthread`); all PC/SC calls for that reader are serialized on it;
  `SCardCancel` is the only cross-thread call (stop). Results leave by queued signals / bounded queues.
- The adapter exposes an explicit RF-field cycle (off ≈ 300 ms, on), needed because the STICKER firmware wakes on field
  edges and releases the tag after 120 s without a served reply.
- A fake PC/SC backend (simulated ST25DV with mailbox, modelled on the Manager app's `FakeSt25dv`) is compiled only with
  `HWIO_TEST_OVERRIDES` (ADR-0087/0127) and selected by `HWIO_FAKE_NFC_SCENARIO`.

## Consequences

- Any PC/SC reader with transparent ISO 15693 support should work; only the ACR1552 is tested.
- Linux users need `pcscd` + `libccid` and a re-plug after installing them (udev rule); the setup/Doctor check
  explains this.
- Feasibility confirmed on 2026-11-06 (plan 0041, feasibility record): the ACR1552 runs the standard PC/SC Part 3
  transparent session for ISO 15693, including RF off/on, and read `get_basic_info` from a STICKER FW 2.0.0 with no
  quirk entry. The quirk table starts empty.

## Amendment 2026-11-24 (ADR-0412)

On an ACS ACR1581 the RF off/on data objects make the reader lose the tag until its USB cable is re-plugged (plan 0041,
addition 2026-11-24). The explicit RF-field cycle of this ADR is therefore no longer "RF off ≈ 300 ms, on" for every
reader: `ReaderQuirks` carries a field-recovery method per reader (ADR-0412). RF off/on (with the unpower + connect
fallback) is used only on readers verified for it (the ACR1552); the ACR1581 and unknown ("standard (untested)") readers
use no automatic recovery and ask the user to lift the STICKER and place it back, until a bench check verifies another
method (decisions N-1, N-2). `hwio nfc console` "cycle" uses the same method and prints it. The `IPcscApi` call list is
unchanged so far; it grows by `reconnect` only if the bench check chooses `SCardReconnect`.
