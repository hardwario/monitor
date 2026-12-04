#pragma once

// Private helpers of libs/crypto shared by the AES-CCM and AES-GCM code (ADR-0342, plan 0068):
// the RAII EVP_CIPHER_CTX and the byte-buffer views handed to libcrypto.

#include "crypto_abi.h"

#include <cstddef>
#include <span>

namespace hwio::crypto::detail {

// RAII EVP_CIPHER_CTX.
class CipherContext {
public:
    explicit CipherContext(const abi::Functions& fn) : m_fn(fn), m_ctx(fn.ctxNew()) {}
    ~CipherContext() {
        if (m_ctx != nullptr) {
            m_fn.ctxFree(m_ctx);
        }
    }
    CipherContext(const CipherContext&) = delete;
    CipherContext& operator=(const CipherContext&) = delete;
    CipherContext(CipherContext&&) = delete;
    CipherContext& operator=(CipherContext&&) = delete;

    [[nodiscard]] abi::CipherCtx* get() const noexcept { return m_ctx; }

private:
    const abi::Functions& m_fn;
    abi::CipherCtx* m_ctx;
};

// libcrypto takes unsigned char buffers; std::byte has the same representation.
inline const unsigned char* in(std::span<const std::byte> data) {
    // Vendor adapter (ADR-0342): byte buffers handed to libcrypto.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<const unsigned char*>(data.data());
}

inline unsigned char* out(std::span<std::byte> data) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<unsigned char*>(data.data());
}

} // namespace hwio::crypto::detail
