# ADR-0517 — Turning J-Link off hides the "Turn on J-Link support?" offer for the rest of the run

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (2026-12-14, plan [0078](../features/0078-first-start-jlink-question.md) § Decisions
  D22: "Hide for the run"). Amends ADR-0507 (J-Link off) and ADR-0508 (auto-detect offer).

## Context

As ADR-0508 was implemented, the `jlink-presence` check runs as soon as J-Link is off. A user who turns J-Link off
while J-Link Software is installed (or a J-Link is plugged in) saw the banner "… Turn on J-Link support?" right after
turning it off, and again at every start until "Don't ask again".

## Options considered

1. Keep it as ADR-0508 reads (offer at once, every start). Not chosen.
2. Hide the offer for the rest of the run in which the user turned J-Link off; later starts follow ADR-0508. Chosen.

## Decision

- When the user turns J-Link off — the Settings › General switch, "No" on Welcome, or "I don't use a J-Link" — no
  offer is shown for the rest of that run, even when J-Link Software is found or a SEGGER USB device is plugged in.
  Nothing is stored for it (`ui/offerJLink` is untouched).
- At the next start the rules of ADR-0508 apply again: the offer can appear unless "Don't ask again" was clicked.

## Consequences

- No banner right after an explicit "off". The every-start offer for a user with J-Link Software installed and
  J-Link off stays (ADR-0508); "Don't ask again" ends it.
- Implemented in `JLinkUseController::store(false)`, through which all three ways of turning J-Link off pass.
