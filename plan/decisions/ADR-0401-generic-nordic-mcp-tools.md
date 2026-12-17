# ADR-0401 — MCP for generic Nordic chips: existing tools with the family as target, new `write_pib`

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D12)

## Context

Every backend feature gets an MCP surface (`plan/0001-architecture.md`). The MCP tools take a device and a `target`
(ADR-0098, ADR-0099); consent categories are Flash, Erase, MemoryWrite, Uicr, Connect (ADR-0101). `flash_lte` forces the
target `lte` (`libs/mcp_tools/src/tools/firmware_tools.cpp:418`). Plan 0039 added `stm32_*` tools because STM32 needs
different operations (unlock, `.bin`); Nordic chips use the same operations as CHESTER.

## Options considered

1. **Existing tools accept the family targets; `flash_lte` accepts any target with modem firmware (`target` required
   on an `nrf` device); new `write_pib` with `confirm: true` (checked before consent) and Erase + Uicr consent in one
   prompt (recommended).**
2. As 1 without `write_pib` (PIB writing only in CLI / GUI).
3. Separate `nordic_*` tools.

## Decision

Proposed: option 1.

## Consequences

- No new consent category; AI clients see one tool more.
- Writing serial numbers and claim tokens by an AI client is possible but needs the explicit argument and the user's
  approval of an erase.
