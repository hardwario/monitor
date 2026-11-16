#pragma once

// Plan 0047 (ADR-0371): the refined probe.not_found / probe.driver_missing when the J-Link library
// lists no probe. Used by the session worker and the probe tools (libs/device only).

#include "hwio/core/error.h"
#include "hwio/core/usb_probe_scanner.h"

#include <filesystem>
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

} // namespace hwio::device::detail
