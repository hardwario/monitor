#include "hwio/sticker/proto/wire.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker::proto {

namespace {

std::unexpected<Error> malformed(std::string_view what) {
    return std::unexpected(
        makeError(ErrorCode::InternalUnexpected, std::format("protobuf: {}", what)));
}

} // namespace

void Writer::rawVarint(std::uint64_t value) {
    while (value >= 0x80) {
        m_data.push_back(static_cast<std::byte>((value & 0x7FU) | 0x80U));
        value >>= 7U;
    }
    m_data.push_back(static_cast<std::byte>(value));
}

void Writer::tag(std::uint32_t field, WireType type) {
    rawVarint((static_cast<std::uint64_t>(field) << 3U) | static_cast<std::uint64_t>(type));
}

void Writer::varint(std::uint32_t field, std::uint64_t value) {
    tag(field, WireType::Varint);
    rawVarint(value);
}

void Writer::int32(std::uint32_t field, std::int32_t value) {
    tag(field, WireType::Varint);
    rawVarint(static_cast<std::uint64_t>(static_cast<std::int64_t>(value)));
}

void Writer::bytes(std::uint32_t field, std::span<const std::byte> value) {
    tag(field, WireType::LengthDelimited);
    rawVarint(value.size());
    m_data.insert(m_data.end(), value.begin(), value.end());
}

void Writer::string(std::uint32_t field, std::string_view value) {
    tag(field, WireType::LengthDelimited);
    rawVarint(value.size());
    for (const char c : value) {
        m_data.push_back(static_cast<std::byte>(c));
    }
}

void Writer::packedVarints(std::uint32_t field, std::span<const std::uint32_t> values) {
    if (values.empty()) {
        return;
    }
    Writer inner;
    for (const std::uint32_t value : values) {
        inner.rawVarint(value);
    }
    bytes(field, inner.data());
}

void Writer::packedSint32(std::uint32_t field, std::span<const std::int32_t> values) {
    if (values.empty()) {
        return;
    }
    Writer inner;
    for (const std::int32_t value : values) {
        inner.rawVarint(zigzag(value));
    }
    bytes(field, inner.data());
}

Result<std::uint64_t> Reader::rawVarint() {
    std::uint64_t value = 0;
    for (unsigned shift = 0; shift < 64; shift += 7) {
        if (m_pos >= m_data.size()) {
            return malformed("truncated varint");
        }
        const auto byte = std::to_integer<std::uint64_t>(m_data[m_pos++]);
        value |= (byte & 0x7FU) << shift;
        if ((byte & 0x80U) == 0) {
            return value;
        }
    }
    return malformed("varint too long");
}

Result<std::optional<Field>> Reader::next() {
    if (m_pos >= m_data.size()) {
        return std::optional<Field>{};
    }
    auto key = rawVarint();
    if (!key) {
        return std::unexpected(std::move(key).error());
    }
    Field field;
    field.number = static_cast<std::uint32_t>(*key >> 3U);
    if (field.number == 0) {
        return malformed("field number 0");
    }
    switch (*key & 0x7U) {
    case 0: {
        field.type = WireType::Varint;
        auto value = rawVarint();
        if (!value) {
            return std::unexpected(std::move(value).error());
        }
        field.varint = *value;
        break;
    }
    case 1:
    case 5: {
        const std::size_t width = (*key & 0x7U) == 1 ? 8 : 4;
        field.type = width == 8 ? WireType::Fixed64 : WireType::Fixed32;
        if (m_pos + width > m_data.size()) {
            return malformed("truncated fixed field");
        }
        for (std::size_t i = 0; i < width; ++i) {
            field.varint |= std::to_integer<std::uint64_t>(m_data[m_pos + i]) << (8U * i);
        }
        m_pos += width;
        break;
    }
    case 2: {
        field.type = WireType::LengthDelimited;
        auto length = rawVarint();
        if (!length) {
            return std::unexpected(std::move(length).error());
        }
        if (*length > m_data.size() - m_pos) {
            return malformed("truncated length-delimited field");
        }
        field.bytes = m_data.subspan(m_pos, static_cast<std::size_t>(*length));
        m_pos += static_cast<std::size_t>(*length);
        break;
    }
    default:
        return malformed(std::format("wire type {}", *key & 0x7U));
    }
    return field;
}

Result<std::vector<std::uint32_t>> packedVarints(const Field& field) {
    std::vector<std::uint32_t> values;
    if (field.type == WireType::Varint) {
        values.push_back(field.u32());
        return values;
    }
    if (field.type != WireType::LengthDelimited) {
        return malformed("repeated scalar with a fixed wire type");
    }
    std::size_t pos = 0;
    while (pos < field.bytes.size()) {
        std::uint64_t value = 0;
        bool done = false;
        for (unsigned shift = 0; shift < 64 && pos < field.bytes.size(); shift += 7) {
            const auto byte = std::to_integer<std::uint64_t>(field.bytes[pos++]);
            value |= (byte & 0x7FU) << shift;
            if ((byte & 0x80U) == 0) {
                done = true;
                break;
            }
        }
        if (!done) {
            return malformed("truncated packed varint");
        }
        values.push_back(static_cast<std::uint32_t>(value));
        if (values.size() > maxMessageSize) {
            return malformed("too many packed values");
        }
    }
    return values;
}

} // namespace hwio::sticker::proto
