#pragma once

// The proto3 wire format, by hand (ADR-0343): varint, zigzag, length-delimited, fixed32/64.
// Writer appends fields to a bounded buffer; Reader walks the fields of one message. Unknown
// fields are skipped by the callers, never an error.

#include "hwio/core/result.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace hwio::sticker::proto {

using Bytes = std::vector<std::byte>;

// Bound of one encoded message (the mailbox holds 256 B; files and tests stay far below).
inline constexpr std::size_t maxMessageSize = 4096;

enum class WireType : std::uint8_t {
    Varint = 0,
    Fixed64 = 1,
    LengthDelimited = 2,
    Fixed32 = 5,
};

[[nodiscard]] constexpr std::uint32_t zigzag(std::int32_t value) noexcept {
    return (static_cast<std::uint32_t>(value) << 1U) ^ static_cast<std::uint32_t>(value >> 31);
}
[[nodiscard]] constexpr std::int32_t unzigzag(std::uint32_t value) noexcept {
    return static_cast<std::int32_t>((value >> 1U) ^ (~(value & 1U) + 1U));
}

class Writer {
public:
    void varint(std::uint32_t field, std::uint64_t value);
    void boolean(std::uint32_t field, bool value) { varint(field, value ? 1 : 0); }
    void sint32(std::uint32_t field, std::int32_t value) { varint(field, zigzag(value)); }
    // int32 as proto3 encodes it (negative values sign-extended to 10 bytes).
    void int32(std::uint32_t field, std::int32_t value);
    void bytes(std::uint32_t field, std::span<const std::byte> value);
    void string(std::uint32_t field, std::string_view value);
    void message(std::uint32_t field, const Writer& nested) { bytes(field, nested.data()); }
    void packedVarints(std::uint32_t field, std::span<const std::uint32_t> values);
    void packedSint32(std::uint32_t field, std::span<const std::int32_t> values);

    [[nodiscard]] std::span<const std::byte> data() const noexcept { return m_data; }
    [[nodiscard]] Bytes take() { return std::move(m_data); }
    [[nodiscard]] std::size_t size() const noexcept { return m_data.size(); }

private:
    void tag(std::uint32_t field, WireType type);
    void rawVarint(std::uint64_t value);

    Bytes m_data;
};

struct Field {
    std::uint32_t number = 0;
    WireType type = WireType::Varint;
    std::uint64_t varint = 0;         // Varint, Fixed32, Fixed64
    std::span<const std::byte> bytes; // LengthDelimited

    [[nodiscard]] std::uint32_t u32() const noexcept { return static_cast<std::uint32_t>(varint); }
    [[nodiscard]] bool boolean() const noexcept { return varint != 0; }
    [[nodiscard]] std::int32_t s32() const noexcept { return unzigzag(u32()); }
    [[nodiscard]] std::int32_t i32() const noexcept { return static_cast<std::int32_t>(varint); }
    [[nodiscard]] Bytes copy() const { return {bytes.begin(), bytes.end()}; }
};

class Reader {
public:
    explicit Reader(std::span<const std::byte> data) noexcept : m_data(data) {}

    // The next field, nullopt at the end. Error: internal.unexpected (malformed data; the caller
    // maps it to its own error).
    [[nodiscard]] Result<std::optional<Field>> next();

private:
    [[nodiscard]] Result<std::uint64_t> rawVarint();

    std::span<const std::byte> m_data;
    std::size_t m_pos = 0;
};

// The values of a repeated scalar field: packed (one length-delimited field) or not (one varint).
[[nodiscard]] Result<std::vector<std::uint32_t>> packedVarints(const Field& field);

} // namespace hwio::sticker::proto
