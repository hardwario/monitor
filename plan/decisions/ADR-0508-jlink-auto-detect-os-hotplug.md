# ADR-0508 — J-Link auto-detect by OS USB hot-plug notifications and a banner

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11, plan [0078](../features/0078-first-start-jlink-question.md) U4, D18, D19,
  D21: "isnt there some sort of system interupt?", then chose OS events + focus check). Extends ADR-0370 / ADR-0441
  (USB presence scan).

## Context

While J-Link is off (ADR-0507) the app offers to turn it on when J-Link Software is installed or a J-Link is plugged
in. Monitor had no USB hot-plug code; the draft proposed a check every 10 s.

## Options considered

1. A `jlink-presence` check every 10 s while the window is active. Not chosen.
2. Only at start and window activation. Not chosen.
3. OS hot-plug notifications on Linux, Windows and macOS, plus the quick lookup of J-Link Software at start and on
   window activation; no timer. Chosen.

## Decision

- New environment check `jlink-presence` in `libs/diag`: `locateLibrary` + `IUsbProbeScanner::scan()`, never loads the
  library, status always Ok; run at start and on window activation on `DiagWorker` with the StartupCheck requester,
  one in flight. Listed by `hwio doctor`; no new CLI command (D21).
- New `IUsbHotplugMonitor` in `libs/diag` reporting only "a USB device with vendor 0x1366 arrived", events coalesced:
  - Linux: `NETLINK_KOBJECT_UEVENT` socket on a `QSocketNotifier`, no libudev; if it cannot be opened, the start /
    activation check alone, logged once.
  - Windows: `CM_Register_Notification` (cfgmgr32, already linked); the callback only sets an atomic flag and posts a
    queued call.
  - macOS: IOKit `IOServiceAddMatchingNotification` on an `IONotificationPort` with a private dispatch queue; links the
    IOKit and CoreFoundation system frameworks.
  - RAII owner, started only while J-Link is off and offers are on; stopped and joined otherwise.
- The offer is a non-modal banner "… Turn on J-Link support?" [Turn on] [Not now] [Don't ask again] (D19);
  [Don't ask again] sets `ui/offerJLink = false`.

## Consequences

- New platform code on three OSes with a fake for tests; the macOS part needs a manual check on real hardware.
- macOS gets plug-in detection for the first time; a probe already plugged in at start is still not seen there (no
  USB scan, ADR-0370).
- Linux netlink may be blocked in a sandbox (Flatpak, open question 7); the fallback keeps the feature working at
  start and on focus.
