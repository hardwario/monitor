# ADR-0487 — Rail and section navigation on the Settings tab

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D8, D9). Amends ADR-0172.

## Context

ADR-0172 shows Settings as its own tab without rail and device bar, over the full width. Testers lose their way
back to Console / Flash (Freelo 34540060), and the long single page has no way to jump to a section
(Freelo 34540429).

## Options considered

1. **Keep ADR-0172, add a Back button.** Rejected: still no orientation.
2. **Rail stays, bound to the last device tab; section list left of the settings column.** Chosen.

## Decision

- The rail is visible on the Settings tab with Settings highlighted; its page items act on the last device tab
  (disabled when there is none).
- A section list (only the sections the current mode shows, plus one revealed by an error) scrolls to the section
  on click and highlights the section at the top while scrolling; hidden below the compact width.

## Consequences

- New `AppViewModel.lastDeviceTabViewModel`; new `SettingsNav.qml` and a QML test.
