# ADR-0482 — 2.1 pre-releases are built from the branch `release/2.1`

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Matej Strnad (plan 0073)

## Context

STICKER support (plans 0041, 0043, 0058, 0068) is ready for staff testing while 2.0.0 is still in release candidates
on `main`. A 2.1 pre-release needs a commit to tag that contains 2.0 rc.7 and STICKER without making `main` 2.1.

## Options considered

1. Branch `release/2.1` (STICKER + the 2.0 line merged in); tag 2.1 pre-releases there; `main` stays 2.0.
2. Merge STICKER into `main`; 2.0 continues on a new `release/2.0` branch.

## Decision

Option 1.

## Consequences

- Every 2.0 RC (and 2.0.0) is merged forward into `release/2.1` with a merge commit; no cherry-picks.
- When 2.0.0 is released, `release/2.1` is merged into `main` and deleted; later 2.1 pre-releases are tagged on `main`.
- Feature plan and ADR numbers stay one sequence across both lines.
- `ci.yml` runs on pushes to `release/**` as well as `main` (chosen 2026-12-08 over a draft pull request into `main`),
  so every push of `release/2.1` gets the full CI matrix.
