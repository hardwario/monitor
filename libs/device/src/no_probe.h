#pragma once

// Plan 0047 (ADR-0441): the refined probe.not_found / probe.driver_missing when the J-Link library
// lists no probe. Used by the session worker and the probe tools (libs/device only).

#include "hwio/core/error.h"
#include "hwio/core/usb_probe_scanner.h"

#include <filesystem>
#include <functional>
#include <memory>

namespace hwio::device::detail {

// The scanner used when none is injected: Windows and macOS platformUsbProbeScanner() (macOS:
// unavailable, so the error stays a plain probe.not_found), elsewhere the sysfs scanner on
// `sysfsRoot`. Test builds (HWIO_TEST_OVERRIDES) only: a non-empty $HWIO_TEST_USB_SYSFS_ROOT
// selects the sysfs scanner on that root on every platform (hermetic CLI / GUI tests).
[[nodiscard]] std::shared_ptr<diag::IUsbProbeScanner>
defaultUsbProbeScanner(const std::filesystem::path& sysfsRoot);

// `original` is a probe.not_found and the library lists no probe: scans once and returns
// noProbeError(). A refined probe.not_found keeps `original.message` (the open-by-serial text
// "No J-Link probe with serial number N found." stays; otherwise it is the default text anyway);
// a probe.driver_missing is used whole (its message names the real problem). The original detail
// is appended to the refined detail.
[[nodiscard]] Error refineNoProbe(const Error& original, diag::IUsbProbeScanner& scanner);

// The USB trees of the access check (ADR-0072, Linux): `sysfsRoot` and `devRoot` as configured;
// test builds (HWIO_TEST_OVERRIDES) only: a non-empty $HWIO_TEST_USB_SYSFS_ROOT replaces them by
// that root and its sibling directory "dev" (the hermetic tree of the CLI / GUI tests).
struct UsbRoots {
    std::filesystem::path sysfs;
    std::filesystem::path dev;
};
[[nodiscard]] UsbRoots usbRoots(const std::filesystem::path& sysfsRoot,
                                const std::filesystem::path& devRoot);

// Plan 0047 Amendment 1: what a failed probe open or an empty probe list is reported as; the one
// order used by the session worker and the probe tools (refineNoProbeError()):
// 1. `networkProbe` (JLinkProbe::openRejectedNetworkProbe(), R2): `error` unchanged.
// 2. A probe.open_failed or probe.not_found becomes usb.access_denied (detail: the inaccessible
//    nodes; `error.detail` appended) when diag::checkUsbAccess() on `roots` finds a J-Link node
//    this user cannot open (R1, ADR-0072; Linux only).
// 3. A probe.not_found is refined by one USB scan (refineNoProbe()) when `noneListed()` (called
//    only then: the open-by-serial path reads the list on this failure path only) is true.
//    `scanner` nullptr = defaultUsbProbeScanner(roots.sysfs).
// Otherwise `error` unchanged.
[[nodiscard]] Error explainProbeError(Error error, bool networkProbe,
                                      const std::function<bool()>& noneListed,
                                      const UsbRoots& roots,
                                      const std::shared_ptr<diag::IUsbProbeScanner>& scanner);

} // namespace hwio::device::detail
