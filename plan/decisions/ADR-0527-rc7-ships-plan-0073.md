# ADR-0527 — 2.0.0-rc.7 ships plans 0069 and 0073 together; no separate rc.8

- **Status:** Accepted
- **Date:** 2026-12-17
- **Decided by:** Matej Strnad (2026-12-17, "Everything as rc.7"; changes plan
  [0073](../features/0073-test-feedback-2026-12-09.md) D18)

## Context

Plan 0073 D18 (2026-12-09) planned the 15 Freelo tasks of 2026-12-09 for 2.0.0-rc.8, after rc.7 (plan 0069) had
shipped with its hardware checks H1–H5. rc.7 was never tagged: by 2026-12-17 the branch `strnad/impl-0069-rc7`
(PR #30) held both plans, with notes for rc.7 and rc.8.

## Options considered

- Ship the branch head as rc.7, one set of notes (chosen).
- Tag rc.7 at the last plan 0069 commit and rc.8 at the head on the same day.
- Ship only plan 0069 as rc.7 and plan 0073 later as rc.8.

## Decision

2.0.0-rc.7 contains plans 0069 and 0073, including J1 (Freelo 34543362, debug power-down on close) once the
PPK2 measurement H0 has been made and plan 0073 S1 is implemented. `packaging/release-notes/v2.0.0-rc.8.md` is
merged into `v2.0.0-rc.7.md` and removed. The next release candidate after rc.7 is rc.8.

## Consequences

- Testers get one release instead of two; the hardware checks of both plans (0069 H1–H5, 0073 H0–H5) are done on
  rc.7.
- Texts that said "since 2.0.0-rc.8" (docs/en/cli.md) say rc.7.
