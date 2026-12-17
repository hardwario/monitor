# ADR-0483 — Power down the target's debug domain when a J-Link session closes

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "DP power-down, hw-gated"; "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md),
  D1–D4).

## Context

After an RTT session the nRF52840 stays in debug interface mode: the app only calls `JLINKARM_Close`, the
CoreSight debug power-up requests (DP CTRL/STAT CDBGPWRUPREQ, CSYSPWRUPREQ) stay set, and CHESTER draws noticeably
more current until it is power-cycled (Freelo 34543362). py-hardwario and rttt do the same and print a
"power-cycle the target" tip. Nordic's nrfjprog clears both requests on close and waits up to 1000 ms for the
acknowledgements. Every final close of a session passes `JLinkProbe::close()`.

## Options considered

1. **Keep `JLINKARM_Close` only and the tip** (reference behaviour). Rejected: users leave devices in the field
   with a raised current.
2. **Reset without halt on every final close.** Certain to leave debug mode, but restarts the firmware on every
   disconnect, against the legacy "attach / detach without reset" behaviour and ADR-0069. Kept as fallback.
3. **Clear CTRL/STAT power-up requests, wait for the ACKs (≤ 1000 ms), then close.** Leaves the firmware
   running. Chosen, provided hardware measurement S0 confirms the current drops.

## Decision

- `JLinkProbe::close(CloseMode)`, default `PowerDownDebug`: when a target was connected and the link is not
  lost, write DP CTRL/STAT = 0 and poll until CDBGPWRUPACK and CSYSPWRUPACK are 0, at most 1000 ms; best effort
  (one warning on failure, library error text discarded); then `JLINKARM_Close`.
- `Keep` for internal closes followed at once by a reopen to the same target.
- Applied also to the release for nRF Util / another program, to the MCU being left on a cross-target reopen,
  and before a reconnect.
- The CLI "power-cycle" tip is printed only when the power-down failed.
- If measurement S0 shows no effect, the fallback (option 2) needs a new confirmation and an amendment here.

## Consequences

- Devices return to their normal current after Disconnect, tab close, quit and CLI exit, without a power cycle.
- A tab close can take up to 1 s longer when the target does not acknowledge (bounded).
- Deviates from the py-hardwario / rttt reference on purpose.
- Tests: mock / scripted API order checks and a fake-library CTRL/STAT state; hardware checks H0 and H3.
