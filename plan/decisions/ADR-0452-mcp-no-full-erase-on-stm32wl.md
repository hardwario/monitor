# ADR-0452 — MCP never erases a whole STM32WL chip and never unlocks one

- **Status:** Accepted
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01, "Refuse over MCP"; plan [0058](../features/0058-sticker-jlink-flashing.md), amendment 2026-12-01, D21)

## Context

ADR-0406 (plan 0058 D4 / D5) adds generic STM32WLE4 / WLE5 parts to the generic STM32 device. A HARDWARIO STICKER is
an STM32WLE5CC, and Monitor cannot tell a STICKER from any other WLE5 over SWD. ADR-0409 refuses a full erase and an
unlock over MCP only on targets with `preserved` ranges (the `sticker` profile's `app` target). The MCP tools of plan
0039 that are on `main` — `stm32_erase` with `erase_all`, the `erase` tool with scope `all`, and `stm32_unlock` — work
on every generic STM32 chip. A STICKER connected as the generic chip `stm32wle5-256k` could therefore be made
factory-blank by an AI client. The user's rule: identity-destroying operations are never offered over MCP or remote
support.

## Options considered

1. Keep the generic STM32WL parts; MCP refuses a full erase and an unlock for every target of the STM32WL family.
2. No generic STM32WL part (plan 0058 D4 option c).
3. Keep as approved (full erase and unlock over MCP behind `confirm` and consent, as for STM32L0).

## Decision

Option 1. `TargetProfile` gets the flag `refuseFullEraseOverMcp`. It is set for the `sticker` `app` target and for
every generic part of the STM32WL family. On such a target the MCP server refuses, with `mcp.tool_not_allowed` and
before any consent prompt:

- `stm32_erase` with `erase_all`, and the `erase` tool with the scope `all`;
- `stm32_unlock`;
- `flash` / `stm32_flash` with an option that erases the whole chip first.

The refusal text for a generic STM32WL chip: "Erasing a whole STM32WL chip is only possible in the app or the CLI: on a
HARDWARIO STICKER it would destroy the serial number and keys." The GUI and the CLI keep these operations for the
generic chip, with the hint of ADR-0406 ("connect it as STICKER to keep its identity"). Remote support is not
affected: the generic STM32 device is not shared (ADR-0421), and the STICKER target follows ADR-0417.

## Consequences

- An AI client can flash and reset an STM32WL chip but cannot make a STICKER factory-blank, whichever device the user
  picked. This amends ADR-0406 and extends ADR-0409.
- STM32L0 chips keep today's MCP behaviour.
- A profile-invariants test: every target whose family is STM32WL, and every target with `preserved` ranges, has
  `refuseFullEraseOverMcp`.
