# ADR-0501 — J-Link cable orientation: show the plugged cable and its red wire, not "pin 1"

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11: "can we do somewhat better the jlink orientation? User does not know
  what pin 1 is"; chose "Cable plugged in + red wire"; cable: "10-pin 1.27 mm flat cable")
  (plan [0074](../features/0074-wizard-3d-models.md), D7). Amends ADR-0489 for the CHESTER cable steps.

## Context

The CHESTER cable steps label "pin 1" (ADR-0489). Users do not know what pin 1 is. The CHESTER-M R3.4 SWD
headers (APP, LTE, LRW) are 2 × 5, 1.27 mm, keyed (pin 7 missing), with a white silkscreen dot next to pin 1.
Users plug in the grey 10-pin 1.27 mm flat cable of the J-Link 9-pin Cortex-M adapter, whose red wire is pin 1.

## Options considered

1. **Show the cable plugged in the right way, label the red wire, say where it goes.** Chosen.
2. **Only relabel "pin 1" as "Red wire here".** Rejected: the user still has to imagine the plug.

## Decision

- The CHESTER cable pictures show the flat-cable plug seated on the header in the correct orientation, close
  enough that the red wire and the white dot are visible.
- The label `red-wire` ("Red wire") replaces `pin-1` on these pictures; `pin-1` stays available for other drawings.
- Each CHESTER cable step text adds: "The red wire goes on the side of the white dot."
- APP pin 1 (bottom right, towards the battery) is deduced from the layout's key gap and stays marked
  "not verified on a board" in `tools/models/README.md` until checked on a real R3.4 board.

## Consequences

- New strings ("Red wire", the step sentence) in all five languages.
- A wrong pin-1 deduction would show the cable reversed: the real-board check is a release blocker for P1.
