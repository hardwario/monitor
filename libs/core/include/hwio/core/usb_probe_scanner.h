#pragma once

// J-Link USB presence: which SEGGER (VID 0x1366) USB devices are connected, and on Windows whether
// their driver works (plan/features/0047-jlink-usb-presence-diagnostics.md, ADR-0370, ADR-0371).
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

#include "hwio/core/result.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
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

} // namespace hwio::diag
