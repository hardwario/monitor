# ADR-0471 — On Linux the app and the CLI ask for the Bluetooth passkey through their own BlueZ agent

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Matej Strnad (plan 0069, U1)
- **Supersedes in part:** ADR-0084 ("the OS starts pairing and shows its passkey dialog" and "the app never types
  passkeys into OS dialogs", for Linux only)

## Context

ADR-0084 relies on the desktop's BlueZ pairing agent on Linux. On Ubuntu 26.04 / GNOME the tester's first pairing
never showed a passkey prompt (2.0.0-rc.6, 2026-12-07; also on 23 Nov with the Bluetooth settings open): the
CHESTER logged `Pairing failed (reason: 4)` at every attempt. Pairing worked only with a separate helper program
acting as agent. Users without that knowledge cannot connect over Bluetooth on Linux at all.

## Options considered

1. Keep ADR-0084, improve the error and the help (bluetoothctl recipe).
2. **Own agent, registered as a normal (not default) agent for the process; explicit `Device1.Pair` before the
   first encrypted access; the GUI shows a passkey dialog, the CLI prompts on a TTY or takes `--passkey` (chosen).**
3. Own agent registered as the **default** agent while the app runs (takes over the desktop's agent).

## Decision

Option 2, on Linux only. The passkey is entered in the app's dialog (prefilled with the profile's default hint
value, ADR-0084) or on the CLI; it is passed to BlueZ once and never stored or logged (ADR-0186 redaction). The
CLI never prompts without a TTY, with `--json` or in `hwio mcp`. If the agent cannot be registered, the old
behaviour (desktop agent) applies. Windows and macOS are unchanged. The BlePairing wizard stays deferred
(ADR-0250); the passkey dialog is not that wizard.

## Consequences

- New Linux-only dependency on QtDBus in `libs/hw/ble` (ADR-0472).
- First connect on Linux pairs explicitly before the CCCD write; must be verified on hardware that BlueZ routes
  the request to our agent (plan 0069 H1, risk R1).
- New translatable texts (dialog, CLI prompt is English only per ADR-0027); docs `bluetooth.md` in five languages
  describe the app's own prompt instead of the desktop dialog for Linux.
