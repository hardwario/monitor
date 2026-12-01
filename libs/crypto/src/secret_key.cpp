#include "hwio/crypto/secret_key.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"

#include <QRandomGenerator>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <qtypes.h>
#include <span>
#include <string>
#include <string_view>

namespace hwio::crypto {

namespace {

int hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

} // namespace

Result<SecretKey> SecretKey::fromHex(std::string_view text) {
    std::string_view rest = text;
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    if (rest.starts_with("0x") || rest.starts_with("0X")) {
        rest.remove_prefix(2);
    }
    SecretKey key;
    std::size_t digits = 0;
    unsigned value = 0;
    for (const char c : rest) {
        if (c == ' ' || c == ':' || c == '-') {
            continue;
        }
        const int digit = hexValue(c);
        if (digit < 0 || digits >= 2 * size) {
            return std::unexpected(
                makeError(ErrorCode::UsageInvalidArgument, "a key must be 32 hexadecimal digits"));
        }
        value = (value << 4U) | static_cast<unsigned>(digit);
        if (++digits % 2 == 0) {
            key.m_bytes.at((digits / 2) - 1) = static_cast<std::byte>(value);
            value = 0;
        }
    }
    if (digits != 2 * size) {
        return std::unexpected(
            makeError(ErrorCode::UsageInvalidArgument, "a key must be 32 hexadecimal digits"));
    }
    return key;
}

SecretKey SecretKey::fromBytes(std::span<const std::byte, size> bytes) noexcept {
    SecretKey key;
    std::ranges::copy(bytes, key.m_bytes.begin());
    return key;
}

SecretKey SecretKey::random() {
    SecretKey key;
    do {
        std::array<std::uint32_t, size / 4> words{};
        QRandomGenerator::system()->fillRange(words.data(), static_cast<qsizetype>(words.size()));
        for (std::size_t i = 0; i < size; ++i) {
            key.m_bytes.at(i) = static_cast<std::byte>((words.at(i / 4) >> ((i % 4) * 8U)) & 0xFFU);
        }
        std::ranges::fill(words, 0U);
    } while (key.isZero());
    return key;
}

std::string SecretKey::toHexForStorage() const {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string text;
    text.reserve(2 * size);
    for (const std::byte b : m_bytes) {
        const auto v = std::to_integer<unsigned>(b);
        text += digits[v >> 4U];
        text += digits[v & 0xFU];
    }
    return text;
}

bool SecretKey::isZero() const noexcept {
    unsigned acc = 0;
    for (const std::byte b : m_bytes) {
        acc |= std::to_integer<unsigned>(b);
    }
    return acc == 0;
}

bool SecretKey::equals(const SecretKey& other) const noexcept {
    unsigned diff = 0;
    for (std::size_t i = 0; i < size; ++i) {
        diff |= std::to_integer<unsigned>(m_bytes.at(i) ^ other.m_bytes.at(i));
    }
    return diff == 0;
}

void SecretKey::wipe() noexcept {
    // Volatile writes: the zeroing is not optimised away as a dead store.
    const std::span<volatile std::byte> bytes(m_bytes.data(), m_bytes.size());
    for (volatile std::byte& b : bytes) {
        b = std::byte{0};
    }
}

} // namespace hwio::crypto
