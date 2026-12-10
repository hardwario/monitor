# ADR-0486 — Hints for wrong commands from the device profile

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D7). Amends ADR-0170 ("no device-specific lists in the app").

## Context

Typing `reboot` on CHESTER gives "reboot: command not found" and the user does not learn the right command
(Freelo 34541580). Command suggestions come from the device's `help` (ADR-0170, ADR-0178) and cannot know what
a user expects from other systems.

## Options considered

1. **No change; rely on suggestions.** Rejected: an unknown word gets no suggestion at all.
2. **A fixed list in the GUI.** Rejected: device knowledge belongs in profiles.
3. **Alias list in the device profile; console marker after "command not found".** Chosen.

## Decision

- `DeviceProfile::commandAliases()`: typed word → command to use. CHESTER: `reboot`, `restart`, `reset` →
  `kernel reboot cold` (verified against `help` before release).
- When the device answers `<cmd>: command not found` and `<cmd>` is an alias, the console adds one marker line
  naming the command and, over J-Link, the Reset button. Nothing is sent automatically.

## Consequences

- Small, bounded per-profile data; other profiles have none.
- GUI only; the CLI console stays raw.
