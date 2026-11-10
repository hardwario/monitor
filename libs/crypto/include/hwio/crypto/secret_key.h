#pragma once

// SecretKey - a 16-byte STICKER secret key or vendor token in memory (ADR-0342, ADR-0344).
// Zeroised in the destructor and when moved from; not implicitly copyable (clone() is explicit);
// it has no formatter or stream operator, so it cannot end up in a log line, an error text,
// --json output or MCP by accident. Only KeyStore turns it into text (toHexForStorage), when it
// writes the key CSV.

#include "hwio/core/result.h"

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace hwio::crypto {

class SecretKey {
public:
    static constexpr std::size_t size = 16;

    // All zero (isZero()).
    SecretKey() noexcept = default;
    ~SecretKey() { wipe(); }
    SecretKey(const SecretKey&) = delete;
    SecretKey& operator=(const SecretKey&) = delete;
    SecretKey(SecretKey&& other) noexcept : m_bytes(other.m_bytes) { other.wipe(); }
    SecretKey& operator=(SecretKey&& other) noexcept {
        if (this != &other) {
            m_bytes = other.m_bytes;
            other.wipe();
        }
        return *this;
    }

    // 32 hexadecimal digits; a "0x" prefix and spaces, ':' and '-' between digits are tolerated
    // (Manager CSV format, ADR-0344). Error: usage.invalid_argument (the text is never quoted).
    [[nodiscard]] static Result<SecretKey> fromHex(std::string_view text);
    [[nodiscard]] static SecretKey fromBytes(std::span<const std::byte, size> bytes) noexcept;
    // 16 bytes from QRandomGenerator::system() (ADR-0344), never all zero.
    [[nodiscard]] static SecretKey random();

    [[nodiscard]] SecretKey clone() const noexcept { return fromBytes(m_bytes); }
    // 32 lowercase hex digits. Used only by KeyStore when writing the key CSV (ADR-0344).
    [[nodiscard]] std::string toHexForStorage() const;
    [[nodiscard]] bool isZero() const noexcept;
    // The raw bytes, for the cipher and the protocol encoder only.
    [[nodiscard]] std::span<const std::byte, size> bytes() const noexcept { return m_bytes; }

    // Constant-time comparison.
    [[nodiscard]] bool equals(const SecretKey& other) const noexcept;

private:
    void wipe() noexcept;

    std::array<std::byte, size> m_bytes{};
};

} // namespace hwio::crypto
