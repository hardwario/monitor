# ADR-0447 — One running app per user, whatever copy

- **Status:** Accepted
- **Date:** 2026-11-30
- **Decided by:** Matej Strnad (2026-11-30, "Approve as recommended", plan 0065 D5)

## Context

The single-instance lock (`gui.lock` in the application data) and the pipe `hwio-monitor-<user>` are per user. With
the portable ZIP (ADR-0444) a user can have an installed and a portable copy, of different versions; both keep
their data in the profile (ADR-0445).

## Options considered

1. **As today: one window per user; starting another copy brings the running one forward (chosen).**
2. Each copy is its own single instance (lock and pipe named by the folder): two GUIs then share the settings file
   and compete for the MCP port and the probes.

## Decision

No change. Starting a portable copy while an installed copy runs (or the reverse) activates the running window,
also when the versions differ. `hwio.exe` of any copy keeps working next to a running GUI (probe locks).

## Consequences

- No second writer of the settings file and no conflict on the MCP port.
- To try another version the user closes the running HARDWARIO Monitor first; the install docs say so.
