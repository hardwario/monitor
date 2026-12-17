# ADR-0402 — GUI: "Nordic chip" in Add device (Advanced / Expert), PIB write in Expert mode

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D13, D14)

## Context

Add device chooses a profile and a target (ADR-0050); plan 0039 adds a "Chip" picker for the STM32 profile. User modes
(ADR-0359) decide how much the app shows; expert maintenance actions are Expert only (ADR-0360). Content dialogs are
views (ADR-0387).

## Options considered

Entry: **"Nordic chip" in the profile picker with a "Chip family" target picker, in every mode, as plan 0039's
"STM32 chip" (not mode-gated; ADR-0359 simplifies only Settings) (recommended)** / Advanced and Expert only (then "STM32
chip" should follow) / CLI only.

PIB write: **Expert mode, Maintenance › Write product information… as a view with the ADR-0038 confirmation
(recommended)** / CLI and MCP only.

## Decision

Proposed: both recommended options. A generic tab has Console, Flash (one firmware card, plus the modem card on nRF91)
and Maintenance (erase code / all, recover, reset).

## Consequences

- Basic-mode users see one more entry in the profile picker, as with "STM32 chip".
- Only supported families are listed (plan 0057 `TargetProfile::supported`).
- `FirmwareSourceViewModel` / `FlashViewModel` move from `app` / `lte` id checks to profile data.
