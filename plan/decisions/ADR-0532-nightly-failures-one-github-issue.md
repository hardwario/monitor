# ADR-0532 — Nightly failures are reported in one GitHub issue

- **Status:** Accepted
- **Date:** 2026-12-28
- **Decided by:** Matej Strnad (2026-12-28: "One GitHub issue"), plan [0082](../features/0082-nightly-tests.md)

## Context

A scheduled run has no author who looks at it; GitHub notifies only the person who last edited the schedule.

## Options considered

1. **One issue, opened on red, commented on each further red run, closed on green (chosen).**
2. Actions status only.
3. A Freelo task or comment: needs an API key as a repository secret.

## Decision

- One issue with the label `nightly`; never more than one open.
- The repository is public: the issue has the commit, the link to the run, failed jobs and at most 50 test names.
  Never log text.
- Only the reporting job has `issues: write`; it checks out only `tools/nightly` and builds
  nothing.

## Consequences

- The label `nightly` has to exist in the repository.
- The Freelo task is not updated automatically.
