#pragma once

// Internal: the platform-independent part of the USB hot-plug monitor (plan/features/0078 step 8b,
// ADR-0508, ADR-0514): which OS notification means "a SEGGER (vendor 0x1366) USB device arrived".
// Compiled and unit-tested on every platform; the OS shims (usb_hotplug_monitor_{linux,win,mac})
// only feed it what the OS delivered.
//
// Bounds: a Linux uevent message is read from at most maxUeventBytes bytes and at most
// maxUeventFields fields are inspected; a Windows symbolic link is read up to
// maxSymbolicLinkChars characters.

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace hwio::diag {

inline constexpr std::size_t maxUeventBytes = 8192;
inline constexpr std::size_t maxUeventFields = 64;
inline constexpr std::size_t maxSymbolicLinkChars = 1024;

// Linux: a kernel uevent (NETLINK_KOBJECT_UEVENT, group 1) is "<action>@<devpath>" followed by
// NUL-separated KEY=value fields. True for ACTION=add of SUBSYSTEM=usb, DEVTYPE=usb_device whose
// PRODUCT ("1366/105/100": vendor/product/bcdDevice in hex without leading zeros) or ID_VENDOR_ID
// (udev's "1366") names the SEGGER vendor. Interfaces (DEVTYPE=usb_interface) carry PRODUCT too
// and do not match. Never throws, never allocates.
[[nodiscard]] bool isSeggerUsbAddUevent(std::span<const char> message) noexcept;

// Windows: the symbolic link of a GUID_DEVINTERFACE_USB_DEVICE arrival, e.g.
// "\\?\USB#VID_1366&PID_0105#000801000001#{a5dcbf10-6530-11d2-901f-00c04fb951ed}". True when
// its hardware ID part names VID_1366 (ASCII case-insensitive). Never throws, never allocates.
[[nodiscard]] bool isSeggerDeviceInterfaceLink(std::wstring_view symbolicLink) noexcept;

// True for the SEGGER USB vendor ID (seggerUsbVendorIdNumeric, 0x1366).
[[nodiscard]] bool isSeggerVendor(std::uint32_t vendorId) noexcept;

// macOS: the first-match notification matches the class only (IOServiceMatching(className)): a
// vendor ID in the matching dictionary of a device class may never match (Apple's USB matching
// rules), so the handler reads each matched device's vendorKey property (a CFNumber) and reports
// an arrival only when isSeggerVendor() holds for it.
struct IoKitUsbMatching {
    std::string_view className; // IOUSBHostDevice (macOS 10.11+; the deployment target is 13.3)
    std::string_view vendorKey; // kUSBVendorID
};

[[nodiscard]] IoKitUsbMatching seggerIoKitMatching() noexcept;

} // namespace hwio::diag
