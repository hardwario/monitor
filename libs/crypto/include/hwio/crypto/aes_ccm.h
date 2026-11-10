#pragma once

// AES-128-CCM (RFC 3610) with the STICKER parameters: 9-byte nonce (L = 6), 16-byte tag (M = 16)
// (ADR-0342; protocol: Manager docs/mailbox.md §4.2). Implemented with the EVP functions of the
// runtime-loaded OpenSSL 3 libcrypto (CryptoLibrary). Thread-safe (no shared state).

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"

#include <cstddef>
#include <span>
#include <vector>

namespace hwio::crypto {

inline constexpr std::size_t ccmNonceSize = 9;
inline constexpr std::size_t ccmTagSize = 16;
// Bound of one sealed / opened message (the mailbox holds 256 B).
inline constexpr std::size_t ccmMaxDataSize = 1024;

// Returns ciphertext ‖ tag (16 B). Errors: dependency.crypto_not_found, internal.unexpected
// (a libcrypto call failed, or data over ccmMaxDataSize).
[[nodiscard]] Result<std::vector<std::byte>>
aesCcmSeal(const SecretKey& key, std::span<const std::byte, ccmNonceSize> nonce,
           std::span<const std::byte> aad, std::span<const std::byte> plaintext);

// Opens ciphertext ‖ tag. Errors: crypto.auth_failed (wrong key, damaged data or tag),
// dependency.crypto_not_found, internal.unexpected.
[[nodiscard]] Result<std::vector<std::byte>>
aesCcmOpen(const SecretKey& key, std::span<const std::byte, ccmNonceSize> nonce,
           std::span<const std::byte> aad, std::span<const std::byte> ctAndTag);

} // namespace hwio::crypto
