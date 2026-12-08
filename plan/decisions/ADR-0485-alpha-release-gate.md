# ADR-0485 — Release gate of 2.1 alphas

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Matej Strnad (plan 0073)

## Context

The RC exit criteria of ADR-0135 (two weeks of use, manual matrix, HIL) are meant for release candidates. Plan 0068
left two deviations open (macOS keychain entitlement not added, Qt Multimedia plugins not shipped).

## Options considered

1. Reduced alpha gate; the 0068 deviations listed as known issues.
2. Reduced gate and fix the deviations first.
3. The full RC gate.

## Decision

Option 1. An alpha is tagged when: CI is green on the commit (Linux tests, macOS and Windows builds, ASan + UBSan,
TSan, clang-tidy, clang-format, QML lint, LFS and include checks); 0 unfinished translations in every language; a
STICKER smoke test with real hardware (NFC and J-Link) passed on Linux and Windows from the release assets; a
downgrade to 2.0.0-rc.x checked on one OS; the release-workflow spot checks of `packaging/RELEASE.md` done.

## Consequences

- The 0068 deviations are named in the release notes and must be closed before 2.1.0-rc.1.
- From 2.1.0-rc.1 the gate of ADR-0135 applies.
