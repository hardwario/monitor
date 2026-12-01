# ADR-0442 — `hwio jlink list` explains an empty list without failing

- **Status:** Accepted
- **Date:** 2026-11-16
- **Decided by:** Matej Strnad (plan [0047](../features/0047-jlink-usb-presence-diagnostics.md), D6)

## Context

ADR-0441 refines every "no probe" message with the USB scan of ADR-0370. `hwio jlink list` does not
fail when the J-Link library lists no probe: it exits 0 with "No J-Link probe found." and an empty
`probes` array. Plan 0047 keeps the exit codes unchanged.

## Options considered

- (a) Keep exit 0 and `probes: []`; add the refined explanation to the text and a `data.noProbe` field to
  the JSON output, only when the list is empty.
- (b) Leave `hwio jlink list` unchanged; refine only the commands that open a probe.

## Decision

(a). With no probe listed, the text output adds the refined cause and what to do under
"No J-Link probe found."; `--json` adds `data.noProbe` = `{code, message, cause, suggestion}`
(`probe.not_found` or `probe.driver_missing`, as in ADR-0441). The field is absent when probes are listed.

## Consequences

- Scripts that read `probes` or the exit code keep working; `data.noProbe` is a new optional field.
- `hwio jlink list` runs the USB scan only when the list is empty.
