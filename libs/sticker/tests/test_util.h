#pragma once

// Helpers of the libs/sticker tests.

#include <cstddef>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::sticker::test {

inline std::vector<std::byte> hex(std::string_view text) {
    std::vector<std::byte> out;
    int high = -1;
    for (const char c : text) {
        int digit = -1;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        }
        if (digit < 0) {
            continue;
        }
        if (high < 0) {
            high = digit;
        } else {
            out.push_back(static_cast<std::byte>((high << 4) | digit));
            high = -1;
        }
    }
    return out;
}

inline std::string toHex(std::span<const std::byte> bytes) {
    std::string text;
    for (const std::byte b : bytes) {
        text += std::format("{:02x}", std::to_integer<unsigned>(b));
    }
    return text;
}

} // namespace hwio::sticker::test
