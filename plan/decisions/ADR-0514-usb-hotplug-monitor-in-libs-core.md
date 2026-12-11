# ADR-0514 — The USB hot-plug monitor lives in `libs/core`, next to the USB probe scanner

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11, plan [0078](../features/0078-first-start-jlink-question.md)
  § Re-verification R5: "Accept all (Recommended)"). Amends ADR-0508 (location of `IUsbHotplugMonitor` only).

## Context

ADR-0508 puts the new `IUsbHotplugMonitor` in `libs/diag` and says cfgmgr32 is "already linked". On `release/2.1`
cfgmgr32 is linked only to `hwio_core` (`libs/core/CMakeLists.txt`), where the USB probe scanner
(`usb_probe_scanner.h`, ADR-0370) and its portable, fake-tested cfgmgr32 layer (`usb_probe_cfgmgr.{h,cpp}`) live.

## Options considered

1. `libs/diag` as in ADR-0508, with a new cfgmgr32 link line (and IOKit / CoreFoundation) on `hwio_diag`.
2. `libs/core` next to `IUsbProbeScanner`, reusing the existing cfgmgr32 link and the portable-parsing pattern. Chosen.

## Decision

- `IUsbHotplugMonitor`, its Linux (netlink uevent), Windows (`CM_Register_Notification`) and macOS (IOKit) implementations
  and the platform-independent event parsing live in `libs/core` (namespace `hwio::diag`, as the scanner); the fake
  for tests lives in `libs/core/tests/support`. IOKit and CoreFoundation are linked to `hwio_core` on macOS.
- The `jlink-presence` environment check stays in `libs/diag` (ADR-0508). Everything else in ADR-0508 is unchanged.

## Consequences

- One place for all USB presence code and its system libraries; `libs/diag` keeps no direct system-library links.
- `hwio_core` gains the macOS IOKit / CoreFoundation framework links.
