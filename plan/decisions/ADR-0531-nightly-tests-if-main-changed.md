# ADR-0531 — Nightly tests without hardware, in the evening when main changed

- **Status:** Accepted
- **Date:** 2026-12-28
- **Decided by:** Matej Strnad (2026-12-28: "Evening, if main changed", "Plan, then daily tests",
  "Approve as recommended", "Night is red until fixed"), plan
  [0082](../features/0082-nightly-tests.md)

## Context

CI runs every test once per push. Rare failures, long runs, the screenshot tests and the real GUI binary are not
covered (Freelo 38089237).

## Options considered

1. **A scheduled evening run that skips when `main` has no commit since the last finished run (chosen).**
2. The long suite after every push to `main`: several runs a day next to CI.
3. Every evening, also without commits.

## Decision

- Workflow `.github/workflows/nightly.yml`, daily at 19:23 UTC and by hand, on GitHub's hosted runners.
- It never gates a merge or a release.
- Hardware tests are a separate workflow and plan; ADR-0140 stays as it is.
- Tests repeat until the first failure: 3 times on linux-asan, linux-tsan and macos-debug, 5 times on windows-debug.
- A test that fails only sometimes makes the night red until it is fixed: no retry, no list of exceptions.
- Fuzzing 60 minutes per target with a corpus kept between nights; soak tests of 60 minutes.
- Screenshots of the whole UI are an artifact kept 14 days, without a pixel comparison.

## Consequences

- A failure is known the next morning and may belong to any commit of that day.
- Changes of the runner images or downloads are noticed only together with the next commit.
