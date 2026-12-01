# ADR-0409 — CLI `hwio sticker app …`; MCP through the existing target tools, identity-destroying operations refused

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad (2026-11-24, as recommended; plan [0058](../features/0058-sticker-jlink-flashing.md) D15, D16)

## Context

ADR-0346 gives `hwio sticker` the NFC commands, including `hwio sticker info`. ADR-0277 named the STM32 commands
`hwio stm32 … --chip` and `hwio chester lrw …`. ADR-0347 keeps the NFC `sticker_*` MCP tools read-only. Every backend
feature also gets a CLI command.

## Options considered

1. `hwio sticker app info|flash|reset|erase|unlock|console` (mirrors `hwio chester app`); MCP: existing
   `flash` / `reset` / `erase` / `stm32_info` tools on the STICKER session (`device = jlink:<SN>`, `target = app`,
   ADR-0098), full erase and `stm32_unlock` refused with `mcp.tool_not_allowed`.
2. Only `hwio stm32 … --chip stm32wle5-256k`.
3. `hwio sticker flash|erase|…` directly in the group.

## Decision

Proposed: option 1. `erase` without `--all` keeps the identity (target `defaultErase = Code`); `--all` and `unlock`
always print what is lost and ask (ADR-0038). `--wait-for-wake SECONDS` bounds the Stop2 retry.

## Consequences

- No clash with the NFC `hwio sticker info` (`hwio sticker app info` is the chip); the word `app` matches CHESTER.
- An AI client can update a STICKER but cannot make it factory-blank; ADR-0347 is unchanged for NFC tools.
