#include "hwio/crypto/aes256_key.h"

#include <QRandomGenerator>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <qtypes.h>
#include <span>

namespace hwio::crypto {

Aes256Key Aes256Key::fromBytes(std::span<const std::byte, size> bytes) noexcept {
    Aes256Key key;
    std::ranges::copy(bytes, key.m_bytes.begin());
    return key;
}

Aes256Key Aes256Key::random() {
    Aes256Key key;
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

bool Aes256Key::isZero() const noexcept {
    unsigned acc = 0;
    for (const std::byte b : m_bytes) {
        acc |= std::to_integer<unsigned>(b);
    }
    return acc == 0;
}

bool Aes256Key::equals(const Aes256Key& other) const noexcept {
    unsigned diff = 0;
    for (std::size_t i = 0; i < size; ++i) {
        diff |= std::to_integer<unsigned>(m_bytes.at(i) ^ other.m_bytes.at(i));
    }
    return diff == 0;
}

void Aes256Key::wipe() noexcept {
    // Volatile writes: the zeroing is not optimised away as a dead store.
    const std::span<volatile std::byte> bytes(m_bytes.data(), m_bytes.size());
    for (volatile std::byte& b : bytes) {
        b = std::byte{0};
    }
}

} // namespace hwio::crypto
