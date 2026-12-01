# ADR-0408 — Prepared STICKER firmware: pinned 2.0.0 release asset with SHA-256

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended; plan [0058](../features/0058-sticker-jlink-flashing.md) D6, D7)

## Context

`hardwario/sticker-firmware` (public, Apache-2.0) publishes per release `hio-sticker-vX.Y.Z-release.hex`,
`-debug.hex`, (since 2.0.0) `-provisioning.hex` and `SHA256SUMS`; GitHub publishes a SHA-256 per asset. v2.0.0 release
hex: 542 568 B, `b8e44421fec9becc1814685b327e862669bfa701490025537e5b06860c3fa3b0`. The LTE firmware (ADR-0165) and
lora-modem (plan 0040, ADR-0278 / ADR-0281) are pinned in the profile and downloaded on first use.

## Options considered

1. Pin the 2.0.0 release asset (URL + SHA-256) in the profile; Expert mode also offers the debug and provisioning
   assets of the same release; download on first use, verify, cache (`sticker-<sha256>.hex`).
2. Look up the latest GitHub release at run time.
3. No prepared firmware, user's file only.

## Decision

Proposed: option 1. A newer STICKER release is a one-line profile change in a small plan.

## Consequences

- Reproducible and verified; works with the existing designated-firmware downloader and the GitHub redirect rule.
- Monitor lags behind new STICKER releases until the profile is bumped; the user's own file is always possible.
- The provisioning image is visible only in Expert mode; it has an RTT shell that can change identity.
