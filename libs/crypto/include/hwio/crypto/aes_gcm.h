#pragma once

// AES-256-GCM (NIST SP 800-38D) with a 12-byte nonce and a 16-byte tag (plan 0068, ADR-0464: the
// encryption of the keys stored in the database of saved STICKERs). Implemented with the EVP
// functions of the runtime-loaded OpenSSL 3 libcrypto (CryptoLibrary, ADR-0342). Thread-safe (no
// shared state). The caller chooses the nonce; it must never repeat for one key (gcmRandomNonce()).

#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace hwio::crypto {

inline constexpr std::size_t gcmNonceSize = 12;
inline constexpr std::size_t gcmTagSize = 16;
// Bounds of one sealed / opened message and of its associated data (stored keys are 16 B).
inline constexpr std::size_t gcmMaxDataSize = 4096;
inline constexpr std::size_t gcmMaxAadSize = 1024;

using GcmNonce = std::array<std::byte, gcmNonceSize>;

// 12 random bytes from QRandomGenerator::system().
[[nodiscard]] GcmNonce gcmRandomNonce();

// Returns ciphertext ‖ tag (16 B). The plaintext may be empty. Errors:
// dependency.crypto_not_found, internal.unexpected (a libcrypto call failed, or data / AAD over
// the bounds).
[[nodiscard]] Result<std::vector<std::byte>>
aesGcmSeal(const Aes256Key& key, std::span<const std::byte, gcmNonceSize> nonce,
           std::span<const std::byte> aad, std::span<const std::byte> plaintext);

// Opens ciphertext ‖ tag. Errors: crypto.auth_failed (wrong key, nonce or AAD, damaged data or
// tag, shorter than a tag, over the bounds), dependency.crypto_not_found, internal.unexpected.
[[nodiscard]] Result<std::vector<std::byte>>
aesGcmOpen(const Aes256Key& key, std::span<const std::byte, gcmNonceSize> nonce,
           std::span<const std::byte> aad, std::span<const std::byte> ctAndTag);

} // namespace hwio::crypto
