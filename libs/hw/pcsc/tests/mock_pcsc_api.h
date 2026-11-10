#pragma once

// GMock of IPcscApi (plan 0041 step 2), shared with the libs/sticker and libs/device tests.

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"

#include <gmock/gmock.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::hw::pcsc::test {

class MockPcscApi : public IPcscApi {
public:
    MOCK_METHOD(Result<Context>, establish, (), (override));
    MOCK_METHOD(Result<std::vector<std::string>>, listReaders, (Context&), (override));
    MOCK_METHOD(Result<StatusChange>, waitStatusChange,
                (Context&, std::span<ReaderState>, std::chrono::milliseconds), (override));
    MOCK_METHOD(Result<Card>, connect, (Context&, std::string_view), (override));
    MOCK_METHOD(Result<std::size_t>, transmit,
                (Card&, std::span<const std::byte>, std::span<std::byte>), (override));
    MOCK_METHOD(Result<std::size_t>, control,
                (Card&, std::uint32_t, std::span<const std::byte>, std::span<std::byte>),
                (override));
    MOCK_METHOD(void, disconnect, (Card&, Disposition), (noexcept, override));
    MOCK_METHOD(void, releaseContext, (RawHandle), (noexcept, override));
    MOCK_METHOD(void, cancel, (RawHandle), (noexcept, override));
};

// "FF C2 00 00" -> bytes.
inline std::vector<std::byte> bytesOf(std::string_view hex) {
    std::vector<std::byte> out;
    unsigned value = 0;
    int digits = 0;
    for (const char c : hex) {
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
        value = (value << 4U) | static_cast<unsigned>(digit);
        if (++digits == 2) {
            out.push_back(static_cast<std::byte>(value));
            value = 0;
            digits = 0;
        }
    }
    return out;
}

} // namespace hwio::hw::pcsc::test
