# ADR-0484 — Bluetooth: stale bond as a pairing failure, help for generic connect failures

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D5). Amends ADR-0227 and ADR-0250.

## Context

rc.7 (ADR-0471) maps a link drop during pairing of an **unbonded** device to `ble.pairing_failed` with Pair.
A computer that still holds a bond the device lost (for example after a reflash) still gets the generic
`ble.connect_failed`, and that error offers only Reconnect: ADR-0227 shows pairing help only for
`not_paired` / `pairing_failed`, and the BlePairing wizard the error names is deferred (ADR-0250), so there is no
"Help me fix this" (Freelo 34539820).

## Options considered

1. **Leave as is until the BlePairing wizard ships.** Rejected: the most common Linux failures stay unexplained.
2. **Stale-bond rule + help note + Troubleshooting wizard's Bluetooth topic.** Chosen.

## Decision

- A drop while waiting for pairing on a bonded device (Linux, Windows; not macOS) is `ble.pairing_failed` with
  the cause "old pairing no longer accepted" and the Pair action.
- `ble.connect_failed` and `ble.no_pairing_agent` show a help note in the error panel and name the Troubleshooting
  wizard (Bluetooth topic) until the BlePairing wizard exists.

## Consequences

- New strings (cause, suggestion, help note) in five languages.
- Fake BLE gains a `staleBond` device field and scenario.
