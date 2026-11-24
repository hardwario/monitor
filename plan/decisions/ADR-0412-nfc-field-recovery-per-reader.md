# ADR-0412 — NFC field recovery per reader; RF off/on only on readers verified for it

- **Status:** Accepted (amends ADR-0341 when accepted)
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended) (plan [0041](../features/0041-sticker-nfc-backend-cli.md), addition
  2026-11-24, decisions N-1, N-2, N-4)

## Context

ADR-0341 gives every reader an explicit RF-field cycle and lets unknown readers use the standard path, which for the
cycle is the PC/SC Part 3 RF off / RF on data objects (`FF C2 00 00 02 83 00` / `… 84 00`). The STICKER firmware
needs field edges (it wakes on them and releases the tag after 120 s), so the session cycles the field after every
restarting command (RebootWait), proactively after 110 s, on a lost mailbox, and on "cycle" in `hwio nfc console`.

On 2026-11-23 an **ACS ACR1581 1S Dual Reader** (PICC slot) ran the transparent ISO 15693 session, the mailbox
enable, write and read correctly, but after the RF off/on data objects it reported "card removed", `SCardConnect`
failed with `SCARD_E_NO_SMARTCARD` (0x8010000C), and it did not detect the tag again — not after 12 s, not after the
STICKER was lifted and replaced; only re-plugging its USB cable recovered it. A direct connection
(`SCARD_SHARE_DIRECT`) for an `SCardControl` escape was refused (0x80100016). So a reader-specific recovery is needed,
and a wrong one costs the user a USB re-plug. Today `IPcscApi` has no reconnect call; the existing fallback is
`disconnect(Unpower)` + a new `connect`.

## Options considered

1. Keep RF off/on as the default for every reader; add an ACR1581 quirk entry only.
2. **Recovery method per reader in `ReaderQuirks`; RF off/on only for readers verified for it (today the ACR1552);
   the ACR1581 uses the method found on the bench, until then it asks the user to lift and re-place the STICKER;
   unknown readers use reconnect with unpower or ask the user (N-2)** (proposed).
3. No automatic field recovery at all; always ask the user to lift and re-place the STICKER.

## Decision (proposed)

- `ReaderQuirks` gains a field-recovery method: `RfDataObjects` (PC/SC Part 3 RF off/on), `ReconnectUnpower`
  (`SCardReconnect(…, SCARD_UNPOWER_CARD)` or disconnect with unpower + connect, whichever the bench check shows
  working), `AskUser` (no automatic recovery: the session reports that the STICKER must be lifted and placed back and
  waits for the tag to come back).
- ACR1552: `RfDataObjects` (verified 2026-11-06). ACR1581 (name prefix `ACS ACR1581`): `AskUser` until a bench
  check with the user present verifies another method; then that method. RF off/on is never sent to a reader that is
  not verified for it. Unknown readers ("standard (untested)"): `ReconnectUnpower` if the bench check shows it working
  on the ACR1581 too (it is verified only on the ACR1552 today), otherwise `AskUser` — user decision N-2.
- `ITagLink::cycleField` keeps its contract ("give the tag a field edge"); the method comes from the quirks.
  `hwio nfc console` "cycle" uses the same method and prints which.
- `IPcscApi` gains `reconnect(Card&, Disposition)` if `SCardReconnect` is chosen (the ADR-0341 call list grows by one).
- A recovery that leaves PC/SC reporting no card for longer than the re-detection time (3 s) ends with an error whose
  suggestion names re-plugging the reader, not only replacing the STICKER.

## Consequences

- No reader is driven into a state that needs a re-plug by a recovery the project has never seen work on it.
- Unknown readers lose the faster RF off/on path; adding a reader to the verified list is one quirk row after a HIL
  run.
- With `AskUser`, restarting commands (save, reboot, key change) on the ACR1581 need the user to lift and re-place
  the STICKER during the reboot window until the bench check is done; the GUI and CLI must say so at the right moment.
- The bench check can wedge the reader again: it is done only with the user present (re-plug), never unattended.
