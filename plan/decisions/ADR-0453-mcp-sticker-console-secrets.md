# ADR-0453 — MCP on the STICKER J-Link console: secrets redacted, identity commands refused

- **Status:** Accepted
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01, "Redact and refuse"; plan [0058](../features/0058-sticker-jlink-flashing.md), amendment 2026-12-01, D22)

## Context

ADR-0405 (plan 0058 D14) gives the J-Link STICKER tab an RTT console for debug and provisioning firmware. That
firmware prints the secret key, claim and vendor tokens and LoRaWAN keys (`config show`, `config secret-key`, …) and
has commands that destroy the identity (`settings erase`, …) (plan 0059 F34, F35, F44). The MCP console tools return
the console of a local tab as it is on screen; `ConsoleRedaction` is applied only to joined remote tabs (plan 0062).
ADR-0416 defines the STICKER secret rules for a shared console (sensitive command prefixes, output prefixes, refused
commands), but its profile data is not written yet (plan 0059 step A5). The user's rules: secrets are never returned
over MCP, and identity-destroying operations are never offered over MCP.

## Options considered

1. MCP applies the ADR-0416 rules to the local STICKER tab: output redacted, secret-setting and identity-destroying
   commands refused.
2. MCP console tools refuse the STICKER J-Link tab entirely.
3. No console on the J-Link STICKER tab (D14 option b).

## Decision

Option 1.

- Plan 0058 writes the ADR-0416 profile data on the `sticker` `app` target: `sensitiveCommandPrefixes`,
  `sensitiveOutputPrefixes`, `refuseRemoteSensitive`, `remoteRefusedSetters` and `remoteRefusedCommands`, with the
  lists of ADR-0416 / plan 0059 "STICKER secrets". (Plan 0059 step A5 keeps the firmware audit U6 and the relay tests.)
- For a local device whose console target has `refuseRemoteSensitive` (STICKER only), every MCP tool and resource
  that returns console lines, command results or command history returns them through `ConsoleRedaction` (as the
  console file does). The screen is unchanged.
- On such a target an AI client's command that the profile refuses from remote (`refusedFromRemote`: sets a sensitive
  value, sets `config serial-number` / `config nonce-counter`, or is one of the refused commands) is **not sent**; the
  tool answers `mcp.tool_not_allowed` ("This command changes the STICKER's identity or keys. It is only possible in
  the app or the CLI.") and the console shows an audit line. No consent prompt is shown for it.
- CHESTER and other profiles keep today's MCP behaviour.
- Sharing the STICKER J-Link tab in a remote support session stays gated (plan 0059 step A0) until plan 0059 phase A2.

## Consequences

- The same lists protect the relay (ADR-0416) and MCP; one profile test covers both.
- The deny-list has the limits ADR-0416 states (it holds while the shell cannot run a command under another name; the
  audit of the debug firmware's commands is plan 0059 U6). The docs say what is hidden, not "everything".
- NFC `sticker_*` MCP tools are unchanged (ADR-0347).
