// The platform-independent matching of USB hot-plug notifications (plan/features/0078 step 8b,
// ADR-0508, ADR-0514).

#include "usb_hotplug_match.h"

#include "hwio/core/usb_hotplug_monitor.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>

namespace hwio::diag {

namespace {

// A whole string of 1..8 hex digits; nullopt otherwise.
std::optional<std::uint32_t> parseHex(std::string_view text) noexcept {
    if (text.empty() || text.size() > 8) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    const char* const first = text.data();
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): from_chars' end, in bounds
    const char* const last = text.data() + text.size();
    const auto [ptr, error] = std::from_chars(first, last, value, 16);
    if (error != std::errc{} || ptr != last) {
        return std::nullopt;
    }
    return value;
}

bool isSeggerVendorHex(std::string_view hex) noexcept {
    const std::optional<std::uint32_t> vendor = parseHex(hex);
    return vendor && isSeggerVendor(*vendor);
}

wchar_t asciiLower(wchar_t c) noexcept {
    return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c - L'A' + L'a') : c;
}

bool equalsIgnoreCase(std::wstring_view text, std::wstring_view lowerNeedle) noexcept {
    return text.size() == lowerNeedle.size() &&
           std::ranges::equal(text, lowerNeedle,
                              [](wchar_t a, wchar_t b) { return asciiLower(a) == b; });
}

} // namespace

bool isSeggerUsbAddUevent(std::span<const char> message) noexcept {
    const std::string_view text(message.data(), std::min(message.size(), maxUeventBytes));
    bool add = false;
    bool usb = false;
    bool device = false;
    bool segger = false;
    std::size_t position = 0;
    for (std::size_t fields = 0; position < text.size() && fields < maxUeventFields; ++fields) {
        std::size_t end = text.find('\0', position);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view field = text.substr(position, end - position);
        position = end + 1;
        const std::size_t equals = field.find('=');
        if (equals == std::string_view::npos) {
            continue; // "add@/devices/...", libudev's header
        }
        const std::string_view key = field.substr(0, equals);
        const std::string_view value = field.substr(equals + 1);
        if (key == "ACTION") {
            add = value == "add";
        } else if (key == "SUBSYSTEM") {
            usb = value == "usb";
        } else if (key == "DEVTYPE") {
            device = value == "usb_device";
        } else if (key == "PRODUCT") {
            segger = segger || isSeggerVendorHex(value.substr(0, value.find('/')));
        } else if (key == "ID_VENDOR_ID") {
            segger = segger || isSeggerVendorHex(value);
        }
    }
    return add && usb && device && segger;
}

bool isSeggerDeviceInterfaceLink(std::wstring_view symbolicLink) noexcept {
    constexpr std::wstring_view needle = L"vid_1366";
    const std::wstring_view text = symbolicLink.substr(0, maxSymbolicLinkChars);
    for (std::size_t at = 1; at + needle.size() <= text.size(); ++at) {
        const wchar_t before = text[at - 1];
        if ((before != L'#' && before != L'\\') ||
            !equalsIgnoreCase(text.substr(at, needle.size()), needle)) {
            continue;
        }
        const std::size_t after = at + needle.size();
        if (after == text.size() || text[after] == L'&' || text[after] == L'#') {
            return true;
        }
    }
    return false;
}

bool isSeggerVendor(std::uint32_t vendorId) noexcept {
    return vendorId == seggerUsbVendorIdNumeric;
}

IoKitUsbMatching seggerIoKitMatching() noexcept {
    return {.className = "IOUSBHostDevice", .vendorKey = "idVendor"};
}

} // namespace hwio::diag
