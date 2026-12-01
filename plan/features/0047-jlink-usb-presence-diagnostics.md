# 0047 — J-Link USB presence in the diagnostics (missing driver on Windows)

- **Status:** In progress (approved 2026-11-16, Matej Strnad)
- **Milestone:** 2.0.0 (after rc.4)
- **Author:** Matej Strnad, Claude
- **Related ADRs:** ADR-0006 (vendor SDKs from the user's installation), ADR-0007 (errors), plan 0008 / 0009
  (setup and connect wizards, checks `usb-access` and `probes`), ADR-0370 (cfgmgr32 scan, no macOS scan),
  ADR-0441 (refined errors everywhere, `probe.driver_missing`), ADR-0442 (`jlink list` `data.noProbe`)
- **Depends on:** nothing new

## Context

Testing 2.0.0-rc.4 on a Windows 11 PC (2026-11-13): J-Link Software 9.94 was installed and found,
the library loaded, but `JLINKARM_EMU_GetList` returned 0 probes. The diagnostic report said:

```
– USB access to J-Link         Not needed on this system
! J-Link probes                None found
  Cause: The USB cable is disconnected or the J-Link is not powered.
  What to do: Check the USB cable between the J-Link and the computer.
```

SEGGER's own J-Link Commander did not see the probe either, while the same probe and cable worked on
Linux: Windows did not bind the J-Link driver (or the device did not enumerate there). Monitor sent the user to the cable, while the likely
cause was the missing SEGGER USB driver. The checks cannot tell these cases apart today:

| What Windows sees | What the library returns | Real cause | Today's message |
|---|---|---|---|
| No SEGGER USB device | 0 probes | cable, port, power, charge-only cable | "check the cable" (right) |
| SEGGER device (VID 0x1366), no driver or a driver problem | 0 probes | SEGGER USB driver missing / broken | "check the cable" (wrong) |
| SEGGER device, J-Link driver OK | 0 probes | probe held / library problem | "check the cable" (wrong) |
| SEGGER device, J-Link driver OK | ≥ 1 probe | — | OK |

On Linux the `usb-access` check already reads sysfs and knows whether a J-Link (VID 0x1366) is
present; on Windows and macOS it is skipped ("Not needed on this system").

## Goals / Non-goals

Goals:

- On Windows, the `usb-access` check finds SEGGER USB devices (VID 0x1366) through the OS device
  database and reports whether the J-Link driver is bound and working.
- When the library lists no probe, the `probes` check and every `probe.not_found` (GUI connect error panel,
  `hwio jlink list`, console, flash; ADR-0441) say which of the rows above applies, with a fitting cause and
  what to do.
- `docs/<lang>/troubleshooting.md`: a "J-Link USB driver (Windows)" section; the "No J-Link found" section
  links to it.

Non-goals:

- Installing or repairing the SEGGER driver from Monitor (Monitor never touches vendor installers, ADR-0006).
- Devices that failed USB enumeration without a vendor ID ("Device Descriptor Request Failed"); these
  are indistinguishable from any other broken USB device and fall into the first row (cable/port).
- J-Link over Ethernet / IP.

## User experience

`usb-access` check, title on Windows **"J-Link USB driver"** (Linux keeps "USB access to J-Link"):

| State | Status | Result text |
|---|---|---|
| no SEGGER USB device | Skipped | No J-Link connected |
| device(s) with the J-Link driver working | OK | Driver ready |
| device without a driver / with a driver problem | Failed | Driver missing (error `probe.driver_missing`) |
| the device database cannot be read | Skipped | Could not be checked |

New error **`probe.driver_missing`** (`ErrorCode::ProbeDriverMissing`):

- Message: "Windows sees a J-Link, but the SEGGER USB driver is not working."
- Cause: "The J-Link USB driver was not installed with the J-Link Software, or Windows reports a problem
  with it (%1)." — %1 is a short reason: "no driver", "driver disabled", "Windows problem code 28", …
- What to do: "Run the J-Link Software installer again with “Install USB Driver for J-Link” checked, then
  unplug the J-Link and plug it in again."
- Details: device instance ID(s), bound service name, CM problem code.

`probes` check / `probe.not_found` when the library lists no probe:

- **No SEGGER device on USB** (Windows; Linux via sysfs): unchanged "check the USB cable", plus the hint
  "Use a cable that carries data and plug the J-Link directly into the computer."
- **Driver missing** (Windows): the `probes` check reports `probe.driver_missing` instead of `probe.not_found`.
- **Device present with a working driver, library lists none**: cause "The J-Link is connected, but the
  J-Link Software does not list it.", what to do "Close other programs that use the J-Link, unplug it and
  plug it in again. If it stays, check it with SEGGER J-Link Commander." Same code `probe.not_found` (ADR-0441).
  Not on macOS: there is no USB scan (ADR-0370).

The setup and connect wizards (plans 0008/0009) show these checks already; no new wizard pages.

## CLI

No new command. `hwio doctor` and `hwio diag report` show the changed `usb-access` / `probes` results;
`--json` gains the new error code `probe.driver_missing` in the check's `error.code`. `hwio jlink list`
and every command that opens a probe report `probe.driver_missing` / the refined `probe.not_found` (ADR-0441). Exit codes unchanged (probe errors keep their
existing exit code).
`hwio jlink list` with no probe listed keeps exit 0 and `probes: []`: the text adds the refined cause and
what to do under "No J-Link probe found.", and `--json` adds `data.noProbe` = `{code, message, cause,
suggestion}`, present only when the list is empty (D6, ADR-0442).

## Design

### USB presence interface (libs/core, ADR-0441: libs/device uses it too)

```cpp
namespace hwio::diag {
struct UsbProbeDevice {
    std::string instanceId;       // Windows device instance ID / Linux sysfs name
    std::uint16_t productId = 0;
    std::optional<std::uint32_t> serialNumber; // from the USB serial string, when numeric
    enum class Driver { Working, Missing, Problem, NotApplicable } driver = Driver::NotApplicable;
    std::string driverDetail;     // service name or "problem code 28"; for Details only
};
class IUsbProbeScanner {
public:
    virtual ~IUsbProbeScanner() = default;
    [[nodiscard]] virtual Result<std::vector<UsbProbeDevice>> scan() = 0; // VID 0x1366, present devices
};
std::unique_ptr<IUsbProbeScanner> platformUsbProbeScanner(); // Linux: sysfs, Windows: cfgmgr32, macOS: none
}
```

- **Windows implementation** (`libs/core/src/usb_probe_scanner_win.cpp`, ADR-0370): Configuration
  Manager API (`cfgmgr32`): `CM_Get_Device_ID_List_SizeW` / `CM_Get_Device_ID_ListW` with the enumerator
  filter `USB` and `CM_GETIDLIST_FILTER_PRESENT`, keep IDs starting with `USB\VID_1366&PID_`; per device
  `CM_Locate_DevNodeW`, `CM_Get_DevNode_Status` (problem code) and
  `CM_Get_DevNode_Registry_PropertyW(CM_DRP_SERVICE)`.
  - Working: status has `DN_STARTED`, no problem code, a service is bound.
  - Missing: no service, or `CM_PROB_FAILED_INSTALL` / `CM_PROB_NOT_CONFIGURED` (28, 1).
  - Problem: any other problem code (e.g. 10, 22, 43); the code goes to `driverDetail`.
  - Composite J-Links (VCOM + J-Link interfaces): the parent device and its children with `VID_1366` are
    all listed; the result is "Working" when the J-Link interface works. Which child is the J-Link
    interface (SEGGER's own driver vs WinUSB, per model) is confirmed on real devices before A2 (risk R1).
  - Buffers are `std::vector<wchar_t>` sized by the `_Size` call; the `PVOID` buffer parameter takes
    `vector.data()` implicitly, so no `reinterpret_cast` is needed (CLAUDE.md). Bounded: at most 64
    SEGGER devices, IDs truncated to 200 characters (documented limits).
  - `cfgmgr32.lib` is a Windows system library (no new third-party dependency), linked only in
    `hwio_core` on Windows. The OS calls go through a thin internal `ICfgMgr` wrapper so the
    classification is unit-tested on every platform.
- **Linux:** the J-Link presence part of the sysfs code (`libs/diag/src/usb_access.cpp`) is moved behind the
  same interface; `driver` is
  `NotApplicable` (the kernel needs no driver; access rights stay in `usb-access`).
- **macOS:** no scanner (`platformUsbProbeScanner()` returns one whose `scan()` reports "not available"; ADR-0370).

### Checks (libs/diag/src/environment.cpp)

- `usb-access` runs on Windows with the scanner (table above); on Linux unchanged.
- `probes` (reads the scan result from the shared state, so it depends on `usb-access`): when
  `enumerate()` returns an empty list, the result is picked from the table in Context: no device →
  `probe.not_found` (cable); driver missing/problem → `probe.driver_missing`; device working →
  `probe.not_found` with the "connected but not listed" cause (ADR-0441).
- `ProbeDriverMissing` is added to `ErrorCode`, the error table (`libs/core/src/error.cpp`), the docs
  anchors test (`DocsAnchors.EveryErrorIdHasAnAnchorInEveryLanguage`) and all five docs languages.

### Beyond the checks (ADR-0441)

The places that turn an empty probe list into `probe.not_found` (`libs/device/src/session_worker.cpp`,
`probe_tools.cpp`) ask an injected `IUsbProbeScanner` once when the list is empty and return the refined
error (libs/device must not depend on libs/diag, hence `libs/core`). No scan when probes are listed (no
cost in the normal path); the scan runs on the session worker thread; a cfgmgr32 query takes
milliseconds.

### Threading, limits

Checks run on the diag check threads as today. The scanner is stateless and re-entrant. Limits:
64 devices, 200-character IDs, one scan per check run / per failed open.

## Decisions requiring user confirmation

| # | Question | Options | Decision (by user) | ADR |
|---|---|---|---|---|
| D1 | Windows API for the device database | cfgmgr32; SetupAPI; WMI / PowerShell | **cfgmgr32** (Matej Strnad, 2026-11-13) | ADR-0370 |
| D2 | Where the refined "no probe" diagnosis appears | checks only; also every `probe.not_found` | **everywhere**: checks, GUI connect error, `hwio jlink list`, console, flash (2026-11-13) | ADR-0441 |
| D3 | macOS | skip; presence via IOKit | **skip** (2026-11-13) | ADR-0370 |
| D4 | "Connected but not listed" | `probe.not_found` with another cause; new `probe.not_listed` | **`probe.not_found`** with another cause and suggestion (2026-11-13) | ADR-0441 |
| D5 | Check title on Windows | "J-Link USB driver"; keep "USB access to J-Link" | **"J-Link USB driver"** (plan approval, 2026-11-16) | — (UI text) |
| D6 | `hwio jlink list` with no probe | (a) exit 0, `probes: []`, refined text + `data.noProbe` {code, message, cause, suggestion} only when empty; (b) unchanged | **(a)** (Matej Strnad, 2026-11-16) | ADR-0442 |

## Implementation steps

- [x] A1 `IUsbProbeScanner`; Linux sysfs implementation moved behind it (no behaviour change); fake scanner for tests.
- [x] A2 Windows cfgmgr32 scanner with the `ICfgMgr` wrapper; unit tests with a fake CM layer.
- [x] A3 `usb-access` on Windows; `probes` refinement; `ProbeDriverMissing` error and texts.
- [x] A4 Refined errors in libs/device for opens and lists (ADR-0441).
- [x] B1 Docs: troubleshooting section and `probe.driver_missing` anchor in en, cs, de, pl, sk;
      translations (0 unfinished).
- [ ] C1 Manual check on Windows: no device; J-Link with the driver; J-Link with the driver uninstalled in
      Device Manager ("Delete the driver software"); EDU Mini and one other model (R1).

## Tests and verification

- Unit: classification (fake CM layer: no devices, working, problem codes 1/10/28/43, no service,
  composite device, more than 64 devices truncated); `probes` refinement for each row with a fake
  scanner and a fake enumerator returning 0 probes; the Linux sysfs scanner unchanged (existing
  `environment_test` cases).
- Windows CI: the real scanner returns an empty list on the runner (no SEGGER device) and does not fail.
- Usual gates: linux-debug, ASan, TSan, tidy, format, qmllint, translations, LFS/includes; Windows and
  macOS CI builds.
- Manual: C1 on a real Windows PC (the case that triggered this plan).

## Implementation notes (2026-11-16)

- **R1, composite J-Links:** the composite parent (`usbccgp`) and the VCOM child (`usbser`) are started
  even when the J-Link interface has no driver. Nodes are grouped per physical probe (the `&MI_xx`
  children via `CM_Get_Parent`); generic services (one constant list: `usbccgp`, `usbser`) do not count
  as evidence. A probe is Working only when a J-Link interface node (any other service) is started
  without a problem code; a J-Link interface without a service or with a problem code is Missing /
  Problem. Service names go to `driverDetail`, so C1 can confirm the real names.
- **Check order:** `probes` reads the `usb-access` scan from the shared state (the runner runs the
  checks in list order) and scans itself when it is absent; no `dependsOn` is added, because a
  Failed / Skipped dependency would skip `probes` in the driver-missing case.
- **Open by serial number with no probe listed** (that `probe.not_found` comes from libs/hw/jlink):
  libs/device lists the probes again on that failure path and refines the error when the list is
  empty; the serial-specific message stays.
- `UsbProbeDevice::problemCode` (optional CM problem code) added for the translated short reason in
  `probe.driver_missing`. *(confirmed by Matej Strnad, 2026-11-16)*
- Found during implementation, *confirmed by Matej Strnad (2026-11-16, "Accept all 5")*:
  - Generic services also include `usbstor` and `hidusb` (mass-storage / HID interfaces of some
    models); `WinUSB` counts as a J-Link driver. C1 confirms the real service names.
  - Linux: when the library lists no probe and a SEGGER device is not accessible, `probes` reports
    `usb.access_denied` (as a probe open does, ADR-0072 review V7) instead of `probe.not_found`;
    `hwio doctor --json` shows that code in the `probes` check.
  - `checkUsbAccess` (Linux) now reports at most 64 SEGGER devices (the scanner's limit); before, only
    the 1024 inspected sysfs entries were bounded.
  - The default texts of `probe.driver_missing` (error table, no placeholders) use the cause without
    "(%1)"; the refined error fills a second translatable cause with the reason. Wizard: `ConnectDevice`,
    as for `probe.not_found`.
  - New interfaces: `EnvironmentContext::usbScanner` / `usbCheckMode` (`UsbCheckMode {Access, Driver,
    None}`), `RegistryOptions::usbScanner`, `device::refineNoProbeError()`; test builds only:
    `HWIO_TEST_USB_SYSFS_ROOT` (the session / probe-tool scan reads that tree; CLI end-to-end tests set
    an empty one).

## Merge notes (2026-11-29)

- `origin/main` (after 2.0.0-rc.5) and `strnad/impl-0060-phase-b` (PR 24) merged into this branch.
  ADR-0371 / ADR-0372 of this plan renumbered to ADR-0441 / ADR-0442 (main uses 0371 / 0372 for plan
  0048 / 0049). The refined texts set both the translated and the English text (main's ADR-0374).
  Main's Connect wizard starts `probe.driver_missing` on the Probe step, as `probe.not_found`; an rc.4 peer
  of a support session receives it as `probe.not_found` (plan 0059's baseline mapping).

## Amendment 1 — review findings before 2.0.0-rc.6 (2026-12-01)

An independent review of the code merged for rc.6 found two defects in the refinement of `probe.not_found`
(ADR-0441). Approved 2026-12-01, Matej Strnad: "Fix 1, 3 and 5" (finding 5 is in plan 0060, Amendment 1).

- **R1 — USB access first, everywhere (Linux).** Only the session worker checks the USB access rights
  (`usbAccessOr`, ADR-0072) before the USB scan. `refineNoProbeError()` (`libs/device/src/session_registry.cpp`),
  used by `hwio jlink list`, `jlink info`, `jlink update-firmware` and the GUI firmware worker (`probe_tools.cpp`),
  goes straight to the scan: without the udev rule the user reads "The J-Link is connected, but the J-Link Software
  does not list it. Close other programs…". Fix: one shared helper in `libs/device` does what the worker does
  (a `usb.access_denied` from `diag::checkUsbAccess` / `usbAccessDeniedError` takes precedence, then the scan); the
  worker and `refineNoProbeError()` both use it, so the order cannot differ again. The sysfs / dev roots come from
  the options as they do in the worker (test overrides unchanged). No new text.
- **R2 — a network J-Link is not refined.** The error "The J-Link N is a network J-Link; network J-Links are not
  supported for sessions yet." is a `probe.not_found` and, with no USB probe listed, got the USB cable hint or was
  replaced by `probe.driver_missing`. Fix: this error is never refined (not by the USB scan and not replaced); it is
  recognised by how `JLinkProbe::open()` creates it (a flag or a distinct internal marker the implementation picks —
  not by comparing texts), in the worker and in `probe_tools.cpp`.
- [x] R1 implemented with tests: `hwio jlink list` / `jlink info` with a fake sysfs tree whose J-Link node is not
      accessible give `usb.access_denied`, not the refined `probe.not_found`.
- [x] R2 implemented with tests: open by the serial number of a network probe with no USB probe keeps message, cause
      and suggestion of the network error, also when the fake scanner reports a missing driver.

Implementation notes (2026-12-01, to be confirmed by the user): the helper is `detail::explainProbeError()` with
`detail::usbRoots()` (`libs/device/src/no_probe.*`); the network error is marked by
`JLinkProbe::openRejectedNetworkProbe()`. Beyond the text above: (1) in test builds `$HWIO_TEST_USB_SYSFS_ROOT` now
also selects the access check's sysfs root and its sibling `dev` directory (otherwise the CLI test would read the
machine's `/sys` and `/dev`); Release builds are unaffected; (2) `RegistryOptions` gained `usbSysfsRoot` / `usbDevRoot`
(defaults `/sys`, `/dev`); (3) the probe tools now run the access check on every failed open by serial number, as the
worker does; (4) `hwio jlink list` without access still starts with "No J-Link probe found.", followed by the
`usb.access_denied` cause and suggestion (`data.noProbe.code` is `usb.access_denied`).

Not in this amendment (after C1 on a real Windows PC): the driver check in the wizards on Windows, the
classification of generic / vanished device nodes, the advice for a disabled device.

## Risks and open points

- **R1** Which device node of a composite J-Link carries the J-Link driver (SEGGER's driver vs WinUSB, per
  model and J-Link Software version): checked on real devices before A2; the classification may look at
  all `VID_1366` nodes and report "Working" if any J-Link interface works.
- **R2** Phantom (unplugged) devices keep problem codes: `CM_GETIDLIST_FILTER_PRESENT` lists present devices only.
- **R3** The triggering PC may also have had a charge-only cable or a failed enumeration; then the new check
  correctly keeps "check the cable". C1 must reproduce the driver case deliberately.
