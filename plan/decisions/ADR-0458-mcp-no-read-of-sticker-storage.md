# ADR-0458 — MCP never reads a STICKER's `storage` area

- **Status:** Accepted
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01, "Refuse on both"; plan [0058](../features/0058-sticker-jlink-flashing.md), amendment 2026-12-01, D24)

## Context

The STICKER keeps its serial number, secret key, claim and vendor tokens, LoRaWAN keys and configuration in the
`storage` NVS partition, the last 16 KiB of its STM32WLE5CC flash (0x0803C000–0x0803FFFF, plan 0058 F5). ADR-0453
keeps these secrets out of every MCP reply that carries console lines. The memory tools do not: `read_memory`
(inline or `to_file`) at 0x0803C000–0x0803FFFF returns the raw NVS bytes, keys included, on the STICKER J-Link target
and on the generic STM32 chip `stm32wle5-256k`. Monitor cannot tell a STICKER from another STM32WLE5 over SWD
(ADR-0406, ADR-0452). The user's rule: secrets are never returned over MCP.

## Options considered

1. Refuse MCP reads of that area on the STICKER target and on the generic STM32WLE5 chip.
2. Refuse them on the STICKER target only.
3. Leave the area readable.

## Decision

Option 1. `TargetProfile` gets `mcpUnreadable` address ranges: the `preserved` range on `sticker:app` and the same
last 16 KiB (0x0803C000–0x08040000) on the generic `stm32wle5-256k`. Both also cover the same 16 KiB through the boot
alias of the flash at 0x00000000 (0x0003C000–0x00040000), which reads the same bytes. Every MCP tool or resource that
returns or saves target memory - `read_memory` inline and `to_file`, and `read_pib` / `read_uicr` (address 0 on an
STM32 target) - refuses a request that overlaps such a range with `mcp.tool_not_allowed` ("This memory area of a
HARDWARIO STICKER holds its keys. It can only be read in the app or the CLI."), before any consent prompt and without
reading. The GUI and the CLI are unchanged.

## Consequences

- An AI client cannot obtain a STICKER's key through SWD, whichever device the user picked.
- A non-STICKER STM32WLE5 board loses MCP reads of its last 16 KiB of flash (and of the alias).
- A profile-invariants test: every target with `preserved` ranges and every STM32WL target has `mcpUnreadable`
  covering them.
- The other MCP paths that return target bytes were checked: a flash verify mismatch names one byte of the image's
  own range (an image never writes `storage`, ADR-0407); the firmware-only erase verifies the writable range only;
  the resources carry no memory. A new memory-returning tool must call the same check.
