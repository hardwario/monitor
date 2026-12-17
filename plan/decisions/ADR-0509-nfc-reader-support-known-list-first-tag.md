# ADR-0509 — NFC reader support: built-in known list, then the first tag, remembered per model

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (interview and decisions of 2026-12-11, plan
  [0079](../features/0079-nfc-reader-capability-check.md) D-U1, D-U2, D1, D2, D3, D10, D11, D12). Amends ADR-0341
  (PC/SC adapter, quirk table).

## Context

The user asked (2026-12-11) to "verify NFC reader if they have support for requested protocols", as soon as a reader
is connected. PC/SC usually cannot tell whether a reader supports raw ISO 15693 transparent exchange until a tag is
on it, and readers are identified only by their PC/SC name (`ReaderInfo.atr` is the tag's ATR, `IPcscApi` has no
`SCardGetAttrib`).

## Options considered

1. Known list + test on the first tag, remembered per reader model. Chosen (D-U2).
2. Test on the first tag only, no list. Not chosen.
3. Vendor escape commands per reader vendor. Not chosen.

## Decision

- Each reader gets a support state **Supported / Not supported (reason) / Not verified yet**, shown as soon as it
  appears (D-U1). Precedence: SAM slot (Not supported) → built-in known list → remembered result → Not verified yet.
  A remembered result never overrides the known list.
- Known list = the built-in reviewed `ReaderQuirks` table gains `support` and `reason`, separate from `verified`
  (HIL passed); entries only after a hardware check (D3).
- "Test on the first tag" is the outcome of the normal first session on the reader's own worker thread, not a separate
  probe (D1): Supported after session start, the ISO 15693 switch and one tag response; Not supported only when the
  reader refuses the session, or refuses the switch while the tag's ATR says ISO 15693; everything else gives no
  verdict.
- Reader model key = the PC/SC name without pcsc-lite index and unit serial (Windows: index), slot part kept (D2).
- Remembered results live in `hwio::Settings`, one JSON string `nfc/testedReaders`, at most 32 models, oldest dropped
  (D11); owned by `NfcReaderSupportStore` in `libs/device`, the worker posts verdicts by a queued call.
- Not-supported results are tested again once after a Monitor version change (D12).
- Only STICKER's protocol (ISO 15693) is classified; the JSON shape leaves room for more protocols (D10).

## Consequences

- No separate probe competes with the STICKER read for the exclusive card.
- Windows and macOS reader name formats are not recorded yet; they are a bench step before release.
- A wrong remembered "Not supported" is limited by the strict negative rule, Test again / `--forget` and D12.
