# ADR-0526 — Motion: 200–400 ms ease-out, no bounce; busy indicators may rotate

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (interview of 2026-12-14, plan [0081](../features/0081-brand-manual.md) D15).

## Context

The manual's motion proposal (p70): ease-out, 200–400 ms in interfaces, no bounces, spins or 3D.

## Options considered

- Keep functional busy spinners (chosen) vs. replace every spinner.

## Decision

- QML transitions use `Theme` duration tokens between 200 and 400 ms and an ease-out curve; no bounce, elastic,
  overshoot or 3D.
- Busy and progress indicators may keep rotating; decorative spins are not used.

## Consequences

- Some animations become slower or faster; no behaviour changes.
