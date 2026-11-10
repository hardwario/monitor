#include "hwio/crypto/aes_ccm.h"

#include "crypto_abi.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/crypto_library.h"
#include "hwio/crypto/secret_key.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <format>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::crypto {

namespace {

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
const unsigned char* in(std::span<const std::byte> data) {
    // Vendor adapter (ADR-0342): byte buffers handed to libcrypto.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<const unsigned char*>(data.data());
}

unsigned char* out(std::span<std::byte> data) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<unsigned char*>(data.data());
}

std::unexpected<Error> failed(std::string_view step) {
    return std::unexpected(
        makeError(ErrorCode::InternalUnexpected, std::format("AES-CCM: {} failed", step)));
}

Result<const abi::Functions*> functions() {
    auto library = CryptoLibrary::instance();
    if (!library) {
        return std::unexpected(std::move(library).error());
    }
    return &(*library)->functions();
}

} // namespace

Result<std::vector<std::byte>> aesCcmSeal(const SecretKey& key,
                                          std::span<const std::byte, ccmNonceSize> nonce,
                                          std::span<const std::byte> aad,
                                          std::span<const std::byte> plaintext) {
    if (plaintext.size() > ccmMaxDataSize || aad.size() > ccmMaxDataSize || plaintext.empty()) {
        return failed("input size");
    }
    auto fnResult = functions();
    if (!fnResult) {
        return std::unexpected(std::move(fnResult).error());
    }
    const abi::Functions& fn = **fnResult;
    const CipherContext ctx(fn);
    if (ctx.get() == nullptr) {
        return failed("EVP_CIPHER_CTX_new");
    }
    if (fn.encryptInitEx(ctx.get(), fn.aes128Ccm(), nullptr, nullptr, nullptr) != 1 ||
        fn.ctxCtrl(ctx.get(), abi::ctrlAeadSetIvLength, static_cast<int>(ccmNonceSize), nullptr) !=
            1 ||
        fn.ctxCtrl(ctx.get(), abi::ctrlAeadSetTag, static_cast<int>(ccmTagSize), nullptr) != 1 ||
        fn.encryptInitEx(ctx.get(), nullptr, nullptr, in(key.bytes()), in(nonce)) != 1) {
        return failed("EVP_EncryptInit_ex");
    }
    int length = 0;
    // CCM: the total plaintext length first, then the AAD, then the data (OpenSSL CCM mode).
    if (fn.encryptUpdate(ctx.get(), nullptr, &length, nullptr,
                         static_cast<int>(plaintext.size())) != 1) {
        return failed("EVP_EncryptUpdate(length)");
    }
    if (!aad.empty() &&
        fn.encryptUpdate(ctx.get(), nullptr, &length, in(aad), static_cast<int>(aad.size())) != 1) {
        return failed("EVP_EncryptUpdate(aad)");
    }
    std::vector<std::byte> result(plaintext.size() + ccmTagSize);
    const std::span<std::byte> cipherPart = std::span(result).first(plaintext.size());
    if (fn.encryptUpdate(ctx.get(), out(cipherPart), &length, in(plaintext),
                         static_cast<int>(plaintext.size())) != 1 ||
        static_cast<std::size_t>(length) != plaintext.size()) {
        return failed("EVP_EncryptUpdate");
    }
    std::array<std::byte, 16> finalBlock{};
    int finalLength = 0;
    if (fn.encryptFinalEx(ctx.get(), out(finalBlock), &finalLength) != 1) {
        return failed("EVP_EncryptFinal_ex");
    }
    const std::span<std::byte> tagPart = std::span(result).last(ccmTagSize);
    if (fn.ctxCtrl(ctx.get(), abi::ctrlAeadGetTag, static_cast<int>(ccmTagSize), out(tagPart)) !=
        1) {
        return failed("EVP_CTRL_AEAD_GET_TAG");
    }
    return result;
}

Result<std::vector<std::byte>> aesCcmOpen(const SecretKey& key,
                                          std::span<const std::byte, ccmNonceSize> nonce,
                                          std::span<const std::byte> aad,
                                          std::span<const std::byte> ctAndTag) {
    if (ctAndTag.size() <= ccmTagSize || ctAndTag.size() > ccmMaxDataSize + ccmTagSize ||
        aad.size() > ccmMaxDataSize) {
        return std::unexpected(makeError(ErrorCode::CryptoAuthFailed,
                                         std::format("AES-CCM: {} B message", ctAndTag.size())));
    }
    auto fnResult = functions();
    if (!fnResult) {
        return std::unexpected(std::move(fnResult).error());
    }
    const abi::Functions& fn = **fnResult;
    const CipherContext ctx(fn);
    if (ctx.get() == nullptr) {
        return failed("EVP_CIPHER_CTX_new");
    }
    const std::span<const std::byte> cipherPart = ctAndTag.first(ctAndTag.size() - ccmTagSize);
    std::array<std::byte, ccmTagSize> tag{};
    std::ranges::copy(ctAndTag.last(ccmTagSize), tag.begin());
    if (fn.decryptInitEx(ctx.get(), fn.aes128Ccm(), nullptr, nullptr, nullptr) != 1 ||
        fn.ctxCtrl(ctx.get(), abi::ctrlAeadSetIvLength, static_cast<int>(ccmNonceSize), nullptr) !=
            1 ||
        fn.ctxCtrl(ctx.get(), abi::ctrlAeadSetTag, static_cast<int>(ccmTagSize), out(tag)) != 1 ||
        fn.decryptInitEx(ctx.get(), nullptr, nullptr, in(key.bytes()), in(nonce)) != 1) {
        return failed("EVP_DecryptInit_ex");
    }
    int length = 0;
    if (fn.decryptUpdate(ctx.get(), nullptr, &length, nullptr,
                         static_cast<int>(cipherPart.size())) != 1) {
        return failed("EVP_DecryptUpdate(length)");
    }
    if (!aad.empty() &&
        fn.decryptUpdate(ctx.get(), nullptr, &length, in(aad), static_cast<int>(aad.size())) != 1) {
        return failed("EVP_DecryptUpdate(aad)");
    }
    std::vector<std::byte> plaintext(cipherPart.size());
    // In CCM mode the data update verifies the tag: anything but 1 is an authentication failure.
    if (fn.decryptUpdate(ctx.get(), out(plaintext), &length, in(cipherPart),
                         static_cast<int>(cipherPart.size())) != 1) {
        std::ranges::fill(plaintext, std::byte{0});
        return std::unexpected(makeError(ErrorCode::CryptoAuthFailed, "AES-CCM: tag mismatch"));
    }
    return plaintext;
}

} // namespace hwio::crypto
