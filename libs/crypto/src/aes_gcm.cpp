#include "hwio/crypto/aes_gcm.h"

#include "cipher_context.h"
#include "crypto_abi.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"
#include "hwio/crypto/crypto_library.h"

#include <QRandomGenerator>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <qtypes.h>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::crypto {

namespace {

using detail::CipherContext;
using detail::in;
using detail::out;

std::unexpected<Error> failed(std::string_view step) {
    return std::unexpected(
        makeError(ErrorCode::InternalUnexpected, std::format("AES-GCM: {} failed", step)));
}

std::unexpected<Error> authFailed(std::string detail) {
    return std::unexpected(makeError(ErrorCode::CryptoAuthFailed, std::move(detail)));
}

Result<const abi::Functions*> functions() {
    auto library = CryptoLibrary::instance();
    if (!library) {
        return std::unexpected(std::move(library).error());
    }
    return &(*library)->functions();
}

} // namespace

GcmNonce gcmRandomNonce() {
    std::array<std::uint32_t, gcmNonceSize / 4> words{};
    QRandomGenerator::system()->fillRange(words.data(), static_cast<qsizetype>(words.size()));
    GcmNonce nonce{};
    for (std::size_t i = 0; i < gcmNonceSize; ++i) {
        nonce.at(i) = static_cast<std::byte>((words.at(i / 4) >> ((i % 4) * 8U)) & 0xFFU);
    }
    return nonce;
}

Result<std::vector<std::byte>> aesGcmSeal(const Aes256Key& key,
                                          std::span<const std::byte, gcmNonceSize> nonce,
                                          std::span<const std::byte> aad,
                                          std::span<const std::byte> plaintext) {
    if (plaintext.size() > gcmMaxDataSize || aad.size() > gcmMaxAadSize) {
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
    if (fn.encryptInitEx(ctx.get(), fn.aes256Gcm(), nullptr, nullptr, nullptr) != 1 ||
        fn.ctxCtrl(ctx.get(), abi::ctrlAeadSetIvLength, static_cast<int>(gcmNonceSize), nullptr) !=
            1 ||
        fn.encryptInitEx(ctx.get(), nullptr, nullptr, in(key.bytes()), in(nonce)) != 1) {
        return failed("EVP_EncryptInit_ex");
    }
    int length = 0;
    if (!aad.empty() &&
        fn.encryptUpdate(ctx.get(), nullptr, &length, in(aad), static_cast<int>(aad.size())) != 1) {
        return failed("EVP_EncryptUpdate(aad)");
    }
    std::vector<std::byte> result(plaintext.size() + gcmTagSize);
    if (!plaintext.empty()) {
        const std::span<std::byte> cipherPart = std::span(result).first(plaintext.size());
        if (fn.encryptUpdate(ctx.get(), out(cipherPart), &length, in(plaintext),
                             static_cast<int>(plaintext.size())) != 1 ||
            static_cast<std::size_t>(length) != plaintext.size()) {
            return failed("EVP_EncryptUpdate");
        }
    }
    std::array<std::byte, 16> finalBlock{};
    int finalLength = 0;
    if (fn.encryptFinalEx(ctx.get(), out(finalBlock), &finalLength) != 1 || finalLength != 0) {
        return failed("EVP_EncryptFinal_ex");
    }
    const std::span<std::byte> tagPart = std::span(result).last(gcmTagSize);
    if (fn.ctxCtrl(ctx.get(), abi::ctrlAeadGetTag, static_cast<int>(gcmTagSize), out(tagPart)) !=
        1) {
        return failed("EVP_CTRL_AEAD_GET_TAG");
    }
    return result;
}

Result<std::vector<std::byte>> aesGcmOpen(const Aes256Key& key,
                                          std::span<const std::byte, gcmNonceSize> nonce,
                                          std::span<const std::byte> aad,
                                          std::span<const std::byte> ctAndTag) {
    if (ctAndTag.size() < gcmTagSize || ctAndTag.size() > gcmMaxDataSize + gcmTagSize ||
        aad.size() > gcmMaxAadSize) {
        return authFailed(std::format("AES-GCM: {} B message", ctAndTag.size()));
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
    const std::span<const std::byte> cipherPart = ctAndTag.first(ctAndTag.size() - gcmTagSize);
    std::array<std::byte, gcmTagSize> tag{};
    std::ranges::copy(ctAndTag.last(gcmTagSize), tag.begin());
    if (fn.decryptInitEx(ctx.get(), fn.aes256Gcm(), nullptr, nullptr, nullptr) != 1 ||
        fn.ctxCtrl(ctx.get(), abi::ctrlAeadSetIvLength, static_cast<int>(gcmNonceSize), nullptr) !=
            1 ||
        fn.decryptInitEx(ctx.get(), nullptr, nullptr, in(key.bytes()), in(nonce)) != 1) {
        return failed("EVP_DecryptInit_ex");
    }
    int length = 0;
    if (!aad.empty() &&
        fn.decryptUpdate(ctx.get(), nullptr, &length, in(aad), static_cast<int>(aad.size())) != 1) {
        return failed("EVP_DecryptUpdate(aad)");
    }
    std::vector<std::byte> plaintext(cipherPart.size());
    if (!cipherPart.empty() && (fn.decryptUpdate(ctx.get(), out(plaintext), &length, in(cipherPart),
                                                 static_cast<int>(cipherPart.size())) != 1 ||
                                static_cast<std::size_t>(length) != cipherPart.size())) {
        std::ranges::fill(plaintext, std::byte{0});
        return failed("EVP_DecryptUpdate");
    }
    if (fn.ctxCtrl(ctx.get(), abi::ctrlAeadSetTag, static_cast<int>(gcmTagSize), out(tag)) != 1) {
        std::ranges::fill(plaintext, std::byte{0});
        return failed("EVP_CTRL_AEAD_SET_TAG");
    }
    // GCM verifies the tag in the final step: anything but 1 is an authentication failure.
    std::array<std::byte, 16> finalBlock{};
    int finalLength = 0;
    if (fn.decryptFinalEx(ctx.get(), out(finalBlock), &finalLength) != 1) {
        std::ranges::fill(plaintext, std::byte{0});
        return authFailed("AES-GCM: tag mismatch");
    }
    return plaintext;
}

} // namespace hwio::crypto
