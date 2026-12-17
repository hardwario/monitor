# ADR-0485 — Device actions in the device bar, panel actions in the panel toolbar

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D6). Amends ADR-0043 and `plan/gui/design-system.md` §5.

## Context

The console toolbar holds Reset, Share with support and Reconnect next to Batch, Clear and Save view; testers
cannot tell what affects the device and what only the view (Freelo 34540471), and Share, the action support asks
for most, looks like every other button (Freelo 34539762).

## Options considered

1. **Keep one toolbar, restyle Share only.** Rejected: the mixing remains.
2. **Device bar holds device actions; panel toolbar holds panel actions.** Chosen.

## Decision

- Device bar, right of the status: **Share with support…** (primary button, never elided), **Reset ▾** (J-Link),
  **Reconnect**. Visible on every page of a device tab.
- Shell / Log toolbar: Batch…, batch documentation, Clear ▾, Save view…, Follow, Pause, ⋯.
- The console toolbar's compact switch follows the toolbar's width, not the window's.

## Consequences

- Reset and Share become reachable from the Flash page; Reset stays disabled while an operation runs.
- QML tests look the buttons up in the device bar; translation context of the moved strings changes.
