# ADR-0465 — Batch change: a blank form, read first, write only differences, move on after the answer

- **Status:** Proposed
- **Date:** 2026-12-04
- **Decided by:** Matej Strnad (2026-12-04, answers to plan [0068](../features/0068-sticker-batch-changes-and-device-database.md)); Accepted when the plan is approved; D8, D9, D10, D14, D15. Amends plan 0043 (Scan many).

## Context

Plan 0043's "Scan many" can apply a whole template to each STICKER. The user wants to select what to change and then
scan STICKERs in a batch. The Manager's "Batch write" stages only edited fields and writes them blindly with a restart.

## Decision

- The Batch tool has the modes **Read** (as before) and **Change**. Change starts from a **blank configuration
  form**: only settings the user fills in are selected; "Fill from template" and "Fill from file" select what the source
  contains. The option "apply template to each" is removed.
- **Alarms** may be selected (they replace the whole alarm table); **1-Wire** addresses and slot types cannot.
- Each STICKER is **read first**; with nothing differing it is "already set" and is neither written nor restarted;
  otherwise only the differing settings are written, with save.
- The batch **does not wait for the restart**: after the STICKER's answer the row is "changed, restarting" and the
  next STICKER can be placed. A STICKER placed again is read and reported as already set.
- A STICKER that cannot be changed (no key, wrong key, firmware 1.4, unsupported configuration version, rejected
  value) is a **failed row** and the run continues; only reader-level errors stop it.
- Every run can be exported as a report CSV; results are recorded in the database (ADR-0466).

## Consequences

- No needless restarts and a meaningful per-device result, at the price of one read per device.
- "Changed" means the STICKER acknowledged the write, not that it restarted with it; placing it again verifies.
- The config form gains a blank mode; the compare-and-write engine lives in `libs/device` and serves GUI and CLI.
