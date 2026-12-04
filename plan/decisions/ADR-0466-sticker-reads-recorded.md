# ADR-0466 — Every STICKER read is recorded: facts, last result and a change log; MCP records but never lists

- **Status:** Proposed
- **Date:** 2026-12-04
- **Decided by:** Matej Strnad (2026-12-04, answers to plan [0068](../features/0068-sticker-batch-changes-and-device-database.md)); Accepted when the plan is approved; D17, D19, D23. Amends ADR-0347.

## Decision

- After every successful read in the **GUI, the CLI and the MCP tools** the database row of that serial is created
  (without a key if none is known) or updated: firmware, configuration version, first / last seen.
- A **change log** per STICKER records reads and writes as differences of non-secret settings (LoRaWAN keys, claim and
  vendor tokens are never logged), at most 200 entries per STICKER, with a retention setting Off / 30 / 60 / 90 days
  (default 90). The last batch result is kept per STICKER.
- A STICKER that could not be opened for lack of a key is still saved without a key (proposed, D23).
- **MCP:** the read-only `sticker_*` tools look keys up and record the read. No tool or resource lists, reads or
  changes the database, and no reply carries database content. ADR-0347's "read-only" refers to the device; the
  record is a local side effect.

## Consequences

- "Connected STICKERs are stored" without an import step; the list also shows devices whose key is still missing.
- An AI client's reads leave non-secret traces in the user's database (visible in the change log).
