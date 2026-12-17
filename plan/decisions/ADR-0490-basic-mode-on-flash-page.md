# ADR-0490 — What Basic mode hides on the Flash page

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D13, D16). Extends ADR-0359.

## Context

ADR-0359 limited the UI mode to Settings and expert maintenance actions. Basic users still see "Halt the CPU
after flashing", the Maintenance section and application backups on the Flash page (Freelo 34539628, 34540572).

## Options considered

1. **Keep ADR-0359's reach.** Rejected.
2. **Hide them in Basic, keep every troubleshooting path working.** Chosen.

## Decision

- Basic hides: the Halt option, the Maintenance section unless troubleshooting opened it (ADR-0236), the backups
  and "Open backups folder". UICR and STM32 options stay when they apply (ADR-0036).
- Advanced and Expert unchanged.

## Consequences

- `FlashViewModel.advancedOptions`; QML tests per mode; docs mention what Basic hides.
