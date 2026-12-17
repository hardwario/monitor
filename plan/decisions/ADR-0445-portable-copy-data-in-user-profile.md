# ADR-0445 — A portable copy keeps its data in the user's profile

- **Status:** Accepted
- **Date:** 2026-11-30
- **Decided by:** Matej Strnad (2026-11-30, "Approve as recommended", plan 0065 D1)

## Context

Settings, the MCP token, logs, crash dumps, console files and history, backups, the firmware cache, command trees,
the J-Link library copies, the probe and Bluetooth locks and the single-instance lock all live in the per-user
standard locations, read at about 14 separate call sites (table in plan 0065). "Portable" often means that the data
travels with the folder.

## Options considered

1. **The same per-user locations as the installed app (chosen).**
2. Always a `data\` folder next to the executables (locks and J-Link library copies still in the profile): needs a
   central path module, a new error for a folder that cannot be written, translations.
3. The profile by default, `data\` when the user creates that folder.

## Decision

A portable copy uses `%APPDATA%\HARDWARIO\Monitor.ini` and `%LOCALAPPDATA%\HARDWARIO\Monitor` exactly as an
installed copy does. "Portable" means: no installer, no administrator rights, runs from any folder. No path code
changes.

## Consequences

- A portable and an installed copy share settings, history, the firmware cache and the MCP token; a settings file
  written by a newer version is read-only for an older one (ADR-0025).
- The probe and Bluetooth locks are shared without a special case: two copies never open the same J-Link.
- The MCP token keeps its owner-only ACL, and no console file or token travels on a stick that can be lost.
- **The copy is portable, the data is not:** from a USB stick every computer starts with its own settings and
  keeps its own logs, console files and token. Deleting the folder leaves the data in the profile. The install and
  privacy docs say both.
- Data next to the executables remains possible later as a new ADR (options 2 and 3 describe what it needs).
