# ADR-0370 — J-Link USB devices on Windows are found with cfgmgr32; macOS is not scanned

- **Status:** Accepted
- **Date:** 2026-11-13
- **Decided by:** Matej Strnad (plan [0047](../features/0047-jlink-usb-presence-diagnostics.md), D1 and D3)

## Context

When the J-Link library lists no probe, Monitor cannot tell a disconnected cable from a J-Link that
Windows sees without a working SEGGER USB driver (found while testing 2.0.0-rc.4 on Windows 11). The
Windows device database knows both: whether a SEGGER device (USB VID 0x1366) is present and whether a
driver is bound and started. Linux already scans sysfs for the `usb-access` check. macOS needs no driver
for a J-Link.

## Options considered

- **Windows:** Configuration Manager API (`cfgmgr32`); SetupAPI (`SetupDiGetClassDevs` and friends);
  WMI or a PowerShell subprocess.
- **macOS:** skip; presence only through IOKit.

## Decision

- On Windows, SEGGER USB devices and their driver state are read with `cfgmgr32`
  (`CM_Get_Device_ID_ListW` with the `USB` enumerator and `CM_GETIDLIST_FILTER_PRESENT`,
  `CM_Get_DevNode_Status`, `CM_Get_DevNode_Registry_PropertyW(CM_DRP_SERVICE)`), behind an
  `IUsbProbeScanner` interface. Linux keeps its sysfs scan behind the same interface.
- macOS is not scanned; its `usb-access` check stays "Not needed on this system".

## Consequences

- `cfgmgr32.lib` (a Windows system library, not a third-party dependency) is linked on Windows only.
- Buffers are `std::vector<wchar_t>` passed as `PVOID`; no `reinterpret_cast`.
- The OS calls sit behind a thin internal wrapper so that the classification is unit-tested on every platform.
- On macOS the "J-Link connected but not listed" case cannot be told apart from a disconnected cable.
