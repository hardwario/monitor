# ADR-0513 — Saved CHESTERs in connecting, and the change log of configuration writes

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11, plan [0075](../features/0075-saved-chesters-device-database.md) D13, D15).
  Extends ADR-0466 (change log).

## Decision

- The saved name appears in the device bar and next to the address in the Bluetooth scan list; the Saved devices page
  has **Connect via Bluetooth** for a saved CHESTER (D15).
- A CHESTER's change log records configuration writes made by Monitor features (batch config, plan 0076) and `…
  config …` commands typed in the GUI or CLI console or sent by MCP, with the values of sensitive commands (LoRaWAN
  keys, LTE user / password) stored as `<redacted>`. An accepted `ble config passkey` updates the saved passkey instead
  of appearing in the log. A before / after `config show` diff is left to plan 0076 (D13).
- Entries are bounded (200 per CHESTER plus 0068's retention, 16 KiB each).

## Consequences

- Support can see what was changed on a saved CHESTER and from where (GUI, CLI, MCP, batch), without secrets.
