# ADR-0507 — "J-Link off" hides the J-Link UI, independent of the user mode

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11, plan [0078](../features/0078-first-start-jlink-question.md) U3, U4, D8,
  D9, D11, D13–D17, D20). Amends ADR-0359 / ADR-0361 (user modes, hidden setting revealed for one visit) and ADR-0081
  (a new tab opens in the last transport).

## Context

A user who answers "No J-Link" (ADR-0506) should not see J-Link pages they cannot use, but must be able to get them
back and must never be locked out by an error that points to J-Link.

## Options considered

1. Hide the full set (Choose device on Bluetooth / NFC, J-Link view, Flash, J-Link and nRF Util settings, J-Link Help
   entries). Chosen (D11).
2. Change Choose device only. Not chosen.
3. Implement it as a pseudo-mode inside `UiModeController` vs. its own controller. Own controller chosen (D20).

## Decision

- `JLinkUseController` (own, not part of the user mode) with a `needsJLink` flag on page and Settings section
  descriptors. Mode and J-Link use are two independent filters.
- While off: a new tab opens on Bluetooth (or NFC); the J-Link view, Flash, the J-Link and nRF Util Settings sections
  and Help › "Connect a device…" / "Flash firmware (guided)…" are hidden. Basic mode texts are unchanged (D8).
- Turning back on: a switch in Settings › General (and the auto-detect offer, ADR-0508). Without J-Link Software the
  setup wizard opens at the J-Link Software step (D9).
- Errors and guides that point to J-Link stay reachable (ADR-0361 spirit) and the error panel adds [Turn on J-Link]
  (D13). No Bluetooth and no NFC → Choose device shows an empty state with [Turn on J-Link] (D16).
- Per tab (D17): a tab whose transport is J-Link keeps its J-Link items until it chooses another device; a busy tab is
  never interrupted.
- CLI and MCP are unaffected (D14): an MCP `connect` may still open a J-Link tab. Remote-support tabs are unchanged
  (D15).

## Consequences

- Plans that add non-J-Link pages (serial transport of plan 0071, NFC of plan 0042) must not mark them `needsJLink`;
  a Flash page that gains non-J-Link actions needs the flag per action rather than per page.
- Support instructions ("open the Flash page") must mention the switch for No-J-Link users; the docs say where it is.
