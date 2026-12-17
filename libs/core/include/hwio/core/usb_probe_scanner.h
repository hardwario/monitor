#pragma once

// J-Link USB presence: which SEGGER (VID 0x1366) USB devices are connected, and on Windows whether
// their driver works (plan/features/0047-jlink-usb-presence-diagnostics.md, ADR-0370, ADR-0441).
// In libs/core because libs/device (refined probe errors) and libs/diag (checks) both use it.
//
//   Linux:   <sysfsRoot>/bus/usb/devices (driver: NotApplicable, the kernel needs none)
//   Windows: Configuration Manager (cfgmgr32), present devices with the enumerator "USB"
//   macOS:   no scan; scan() returns io.read_failed ("not available", ADR-0370)
//
// Bounds (documented limits): at most maxUsbProbeDevices devices are returned, instance IDs are
// truncated to maxUsbProbeIdLength characters, at most maxUsbProbeSysfsEntries sysfs entries are
// inspected and each sysfs attribute read is at most maxUsbProbeAttributeBytes bytes.
// Not thread-safe: one scanner per thread (the scan has no shared state).

#include "hwio/core/error.h"
#include "hwio/core/result.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace hwio::diag {

inline constexpr std::size_t maxUsbProbeDevices = 64;
inline constexpr std::size_t maxUsbProbeIdLength = 200;
inline constexpr std::size_t maxUsbProbeSysfsEntries = 1024;
inline constexpr std::size_t maxUsbProbeAttributeBytes = 256;

struct UsbProbeDevice {
    std::string instanceId; // Windows device instance ID / Linux sysfs name
    std::uint16_t productId = 0;
    std::optional<std::uint32_t> serialNumber; // from the USB serial string, when numeric
    enum class Driver : std::uint8_t {
        Working,
        Missing,
        Problem,
        NotApplicable
    } driver = Driver::NotApplicable;
    std::string driverDetail; // service name or "problem code 28"; for Details only
    // Windows: the CM problem code of a Missing / Problem driver (CM_PROB_*), nullopt when none.
    std::optional<std::uint32_t> problemCode;
};

class IUsbProbeScanner {
public:
    IUsbProbeScanner() = default;
    IUsbProbeScanner(const IUsbProbeScanner&) = delete;
    IUsbProbeScanner& operator=(const IUsbProbeScanner&) = delete;
    IUsbProbeScanner(IUsbProbeScanner&&) = delete;
    IUsbProbeScanner& operator=(IUsbProbeScanner&&) = delete;
    virtual ~IUsbProbeScanner() = default;
    // VID 0x1366, present devices. Errors: io.read_failed (the device list cannot be read).
    [[nodiscard]] virtual Result<std::vector<UsbProbeDevice>> scan() = 0;
};

// Linux: sysfs, Windows: cfgmgr32, macOS: none (scan() fails with io.read_failed).
[[nodiscard]] std::unique_ptr<IUsbProbeScanner> platformUsbProbeScanner();

// The sysfs scanner on any root (tests, libs/diag's checkUsbAccess). Entries without busnum /
// devnum (interfaces) are skipped; the result is in directory order.
[[nodiscard]] std::unique_ptr<IUsbProbeScanner>
sysfsUsbProbeScanner(std::filesystem::path sysfsRoot = "/sys");

// The error to report when the J-Link library lists no probe, refined by a USB scan (ADR-0441):
//   scan failed / unavailable (macOS)        probe.not_found, default texts
//   no SEGGER device                         probe.not_found, plus "use a data cable" hint
//   a device with a Missing / Problem driver probe.driver_missing (when none is Working)
//   device(s) present, driver Working / n.a. probe.not_found, "connected, but not listed"
// Texts are translated (context "hwio::core"); `detail` lists the instance IDs (and drivers).
[[nodiscard]] Error noProbeError(const Result<std::vector<UsbProbeDevice>>& scan);

// probe.driver_missing for the devices with a Missing / Problem driver in `devices` (the
// usb-access check on Windows and noProbeError()).
[[nodiscard]] Error driverMissingError(const std::vector<UsbProbeDevice>& devices);

// At most this many connected serial numbers are named by serialNotConnectedError().
inline constexpr std::size_t maxListedSerialNumbers = 8;

// Plan 0060 B3 (D10): probe.not_found for a serial number (`-n`) that is not connected while
// other J-Links are listed, the case noProbeError() (no probe listed at all) does not cover.
// The message names `serialNumber`, the cause lists `connected` (USB J-Links only, at most
// maxListedSerialNumbers, then "…"), the suggestion offers them. Texts translated (context
// "hwio::core") with their English copies (ADR-0374). `connected` is not empty.
[[nodiscard]] Error serialNotConnectedError(std::uint32_t serialNumber,
                                            std::span<const std::uint32_t> connected,
                                            std::string detail = {});

} // namespace hwio::diag
