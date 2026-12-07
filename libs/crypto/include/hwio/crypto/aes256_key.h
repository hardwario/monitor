#pragma once

// Aes256Key - a 32-byte AES-256 key in memory (plan 0068, ADR-0464: the master key of the
// database of saved STICKERs). Same rules as SecretKey (ADR-0344): zeroised in the destructor and
// when moved from, not implicitly copyable (clone() is explicit), no formatter, no stream
// operator, no text form, so it cannot end up in a log line, an error text, --json output or MCP.

#include <array>
#include <cstddef>
#include <span>

namespace hwio::crypto {

class Aes256Key {
public:
    static constexpr std::size_t size = 32;

    // All zero (isZero()).
    Aes256Key() noexcept = default;
    ~Aes256Key() { wipe(); }
    Aes256Key(const Aes256Key&) = delete;
    Aes256Key& operator=(const Aes256Key&) = delete;
    Aes256Key(Aes256Key&& other) noexcept : m_bytes(other.m_bytes) { other.wipe(); }
    Aes256Key& operator=(Aes256Key&& other) noexcept {
        if (this != &other) {
            m_bytes = other.m_bytes;
            other.wipe();
        }
        return *this;
    }

    [[nodiscard]] static Aes256Key fromBytes(std::span<const std::byte, size> bytes) noexcept;
    // 32 bytes from QRandomGenerator::system(), never all zero.
    [[nodiscard]] static Aes256Key random();

    [[nodiscard]] Aes256Key clone() const noexcept { return fromBytes(m_bytes); }
    [[nodiscard]] bool isZero() const noexcept;
    // The raw bytes, for the cipher and the key's own storage (keychain, key file) only.
    [[nodiscard]] std::span<const std::byte, size> bytes() const noexcept { return m_bytes; }

    // Constant-time comparison.
    [[nodiscard]] bool equals(const Aes256Key& other) const noexcept;

private:
    void wipe() noexcept;

    std::array<std::byte, size> m_bytes{};
};

} // namespace hwio::crypto
