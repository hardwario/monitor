# ADR-0351 — STICKER debug tools: raw NFC console, re-arm claim, write claim code

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Decision

- Raw console: ISO 15693 / ST25DV frames typed as hex; the permanent lock commands (Lock Block 0x22, Lock AFI 0x28,
  Lock DSFID 0x2A, any flags) are refused (Manager `iso15693_hazards.dart`); history bounded (1000 lines).
- "Unclaim" in Monitor = `claim_active` (re-arm the claim window, optionally with a new claim token) plus verification
  through `get_claim_info`; there is no ATELOS ownership release (ADR-0340). "Write claim code" = `claim_active` with
  a given token.
- In the GUI the debug tools are behind an "Advanced tools" toggle in Settings (off by default); in the CLI they are
  normal commands with `--yes`.
