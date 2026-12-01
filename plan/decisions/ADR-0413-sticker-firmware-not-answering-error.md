# ADR-0413 — A STICKER firmware 2.0 that does not answer is not reported as legacy firmware

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended) (plan [0041](../features/0041-sticker-nfc-backend-cli.md), addition
  2026-11-24, decision N-3)

## Context

`sticker.legacy_firmware` ("This STICKER runs firmware 1.4 or has a faulty NFC mailbox.", suggestion: update the
firmware over J-Link or use the Manager app) is reported both when MB_EN is refused and when MB_EN sticks but no
`get_basic_info` reply comes. On 2026-11-23 a STICKER with firmware 2.0.0 was hung: VCC_ON stayed 1 for minutes,
MB_EN stuck, the request was never read (MB_CTRL_Dyn 0x85/0x95 for 1.3 s, then HOST_MISS), the static GPO was 0xD8
and MB_MODE 1 (values only firmware 2.0 writes; 1.4.0 writes GPO 0xC8; the two differ by RF_PUT_MSG_EN, 0x10), and a
stale `hio.stck:inf` NDEF record claimed firmware 1.4.0 (Manager `docs/mailbox.md` §10.3: stale on reflashed
units). Monitor said "legacy firmware", which pointed the user the wrong way; removing and inserting the battery fixed
the unit.

## Options considered

1. **A new stable error code for "firmware 2.0 present but not answering"** (e.g. `sticker.firmware_not_answering`),
   chosen when MB_EN sticks, VCC_ON = 1, no reply, and the static configuration shows firmware 2.0 (MB_MODE = 1 and
   GPO has RF_PUT_MSG_EN); suggestion "Remove the battery and insert it again." (proposed).
2. Keep `sticker.legacy_firmware` and vary its cause and suggestion by the static registers.
3. Keep the current error; document the battery hint in the troubleshooting entry only.

## Decision (proposed)

- Bootstrap failures are classified from the tag's static configuration and dynamic registers only — **never from
  the NDEF `hio.stck:inf` record** (§10.3).
- MB_EN refused (MB_MODE = 0) → `sticker.legacy_firmware` (unchanged).
- MB_EN sticks, VCC_ON = 1, no `get_basic_info` reply, MB_MODE = 1 and GPO has RF_PUT_MSG_EN → new code (option 1),
  "The STICKER firmware does not answer." / cause "The firmware 2.0 is running but did not read the request." /
  suggestion "Remove the battery, insert it again and place the STICKER back on the reader."
- Any other combination (registers unreadable, MB_MODE = 1 without RF_PUT_MSG_EN, …) → `sticker.legacy_firmware`
  with the register values in the detail, as today.
- The detail always carries the raw values (EH_CTRL_Dyn, MB_CTRL_Dyn, GPO, MB_MODE) for diagnostics.

## Consequences

- One more stable error id with texts in five languages and a troubleshooting entry in the docs.
- Two static-register reads on this failure path only (no cost on the normal path).
- A unit with a genuinely faulty mailbox but firmware-2.0 registers is told to power-cycle first, which is harmless.
