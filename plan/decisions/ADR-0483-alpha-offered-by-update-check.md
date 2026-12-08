# ADR-0483 — 2.1 alphas are published pre-releases, offered to RC testers

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Matej Strnad (plan 0073)

## Context

A running 2.0.0-rc.x includes pre-releases in the update check by default (plan 0016), and 2.1.0-alpha.1 is higher
than any 2.0.0-rc.N, so publishing it offers it to every RC tester.

## Options considered

1. Publish as a GitHub pre-release and accept that RC testers are offered it.
2. Leave the release a draft and share it with chosen testers.
3. Tag the alpha only after 2.0.0 is released.

## Decision

Option 1. The audience of pre-releases is HARDWARIO staff (ADR-0135).

## Consequences

- No change to the update check.
- The release notes say that it is an alpha and how to go back to 2.0.0-rc.x (install it over the alpha; the settings
  schema is the same).
- 2.0 fixes reach alpha users only with the next 2.1 alpha, after the merge forward of ADR-0482.
