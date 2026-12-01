# ADR-0407 — Flashing a STICKER keeps its identity; destroying it is explicit and Expert-only

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended; plan [0058](../features/0058-sticker-jlink-flashing.md) D8–D11)

## Context

The STICKER `storage` partition (NVS, 16 KiB at `0x0803C000`) holds serial number, secret key, claim token, LoRaWAN
keys and configuration. HARDWARIO's bench flashes with sector erase only and forbids a bare `erase`, which makes the
unit factory-blank; only the provisioning process writes the identity back. The plan-0039 defaults (mass erase,
"Erase the whole chip first", Unlock in Maintenance) would all wipe it. An RDP 1 → 0 regression always mass-erases.

## Options considered

1. Profile-declared `preserved` ranges: images touching them are refused; flashing erases only the pages the image
   touches (as today); `erase` without `--all` (`EraseScope::Code`) erases the firmware range and keeps `storage`; full erase and unlock Expert-only with a typed
   confirmation naming what is lost, refused over MCP.
2. Keep the 0039 behaviour with stronger warnings.
3. Back up `storage` to memory or disk and restore it after a mass erase.

## Decision

Proposed: option 1. Option 3 is rejected: it works only at RDP 0, where option 1 already suffices, and it handles
secrets (a disk backup is never written).

## Consequences

- `TargetProfile` gains `preserved` ranges; `EraseScope::Code` on such a target excludes them; operations get a
  `destroysIdentity` flag; a profile-invariants test enforces the combination. No new `EraseScope` value.
- A user with a bricked STICKER needs Expert mode for a full erase and then HARDWARIO to re-provision it.
- Any future device with identity in its flash uses the same mechanism.
