// AES-256-GCM (plan 0068 step B1, ADR-0464) against the AES-256 test cases 13-16 of "The
// Galois/Counter Mode of Operation (GCM)" (McGrew, Viega; the NIST GCM validation vectors, 96-bit
// IV), cross-checked with Python `cryptography` 46 on 2026-12-04; tamper, wrong-key, wrong-nonce
// and wrong-AAD cases; Aes256Key zeroising.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"
#include "hwio/crypto/aes_gcm.h"
#include "hwio/crypto/crypto_library.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::crypto {
namespace {

std::vector<std::byte> hex(std::string_view text) {
    std::vector<std::byte> out;
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        const auto digit = [](char c) {
            return static_cast<unsigned>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
        };
        out.push_back(static_cast<std::byte>((digit(text[i]) << 4U) | digit(text[i + 1])));
    }
    return out;
}

Aes256Key key(std::string_view text) {
    const auto bytes = hex(text);
    return Aes256Key::fromBytes(std::span<const std::byte, Aes256Key::size>(bytes));
}

GcmNonce nonce(std::string_view text) {
    const auto bytes = hex(text);
    GcmNonce out{};
    std::ranges::copy(bytes, out.begin());
    return out;
}

struct Vector {
    std::string_view name;
    std::string_view key;
    std::string_view iv;
    std::string_view plaintext;
    std::string_view aad;
    std::string_view ciphertext;
    std::string_view tag;
};

constexpr std::string_view k15 = "feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308";
constexpr std::string_view p15 =
    "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b"
    "525b16aedf5aa0de657ba637b391aafd255";
constexpr std::string_view c15 =
    "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b105682"
    "8838c5f61e6393ba7a0abcc9f662898015ad";

const std::array vectors{
    Vector{.name = "13",
           .key = "0000000000000000000000000000000000000000000000000000000000000000",
           .iv = "000000000000000000000000",
           .plaintext = "",
           .aad = "",
           .ciphertext = "",
           .tag = "530f8afbc74536b9a963b4f1c4cb738b"},
    Vector{.name = "14",
           .key = "0000000000000000000000000000000000000000000000000000000000000000",
           .iv = "000000000000000000000000",
           .plaintext = "00000000000000000000000000000000",
           .aad = "",
           .ciphertext = "cea7403d4d606b6e074ec5d3baf39d18",
           .tag = "d0d1c8a799996bf0265b98b5d48ab919"},
    Vector{.name = "15",
           .key = k15,
           .iv = "cafebabefacedbaddecaf888",
           .plaintext = p15,
           .aad = "",
           .ciphertext = c15,
           .tag = "b094dac5d93471bdec1a502270e3cc6c"},
    Vector{.name = "16",
           .key = k15,
           .iv = "cafebabefacedbaddecaf888",
           .plaintext = p15.substr(0, 120),
           .aad = "feedfacedeadbeeffeedfacedeadbeefabaddad2",
           .ciphertext = c15.substr(0, 120),
           .tag = "76fc6ece0f4e1768cddf8853bb2d551b"},
};

class AesGcm : public ::testing::Test {
protected:
    void SetUp() override {
        if (!CryptoLibrary::instance()) {
            GTEST_SKIP() << "libcrypto 3 is not installed";
        }
    }
};

TEST_F(AesGcm, NistVectorsSeal) {
    for (const Vector& v : vectors) {
        auto sealed = aesGcmSeal(key(v.key), nonce(v.iv), hex(v.aad), hex(v.plaintext));
        ASSERT_TRUE(sealed) << v.name << ": " << sealed.error().detail;
        std::vector<std::byte> expected = hex(v.ciphertext);
        const auto tag = hex(v.tag);
        expected.insert(expected.end(), tag.begin(), tag.end());
        EXPECT_EQ(*sealed, expected) << "test case " << v.name;
    }
}

TEST_F(AesGcm, NistVectorsOpen) {
    for (const Vector& v : vectors) {
        std::vector<std::byte> wire = hex(v.ciphertext);
        const auto tag = hex(v.tag);
        wire.insert(wire.end(), tag.begin(), tag.end());
        auto opened = aesGcmOpen(key(v.key), nonce(v.iv), hex(v.aad), wire);
        ASSERT_TRUE(opened) << v.name << ": " << opened.error().detail;
        EXPECT_EQ(*opened, hex(v.plaintext)) << "test case " << v.name;
    }
}

TEST_F(AesGcm, TamperWrongKeyNonceAndAadFail) {
    const Vector& v = vectors[3];
    std::vector<std::byte> wire = hex(v.ciphertext);
    const auto tag = hex(v.tag);
    wire.insert(wire.end(), tag.begin(), tag.end());
    const auto aad = hex(v.aad);

    const auto expectAuthFailed = [](const Result<std::vector<std::byte>>& result) {
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, ErrorCode::CryptoAuthFailed);
    };

    for (const std::size_t index : {std::size_t{0}, wire.size() / 2, wire.size() - 1}) {
        auto tampered = wire;
        tampered[index] ^= std::byte{0x01};
        expectAuthFailed(aesGcmOpen(key(v.key), nonce(v.iv), aad, tampered));
    }
    auto wrongKeyBytes = hex(v.key);
    wrongKeyBytes[31] ^= std::byte{0x80};
    expectAuthFailed(aesGcmOpen(Aes256Key::fromBytes(std::span<const std::byte, 32>(wrongKeyBytes)),
                                nonce(v.iv), aad, wire));
    expectAuthFailed(aesGcmOpen(key(v.key), nonce("cafebabefacedbaddecaf889"), aad, wire));
    auto wrongAad = aad;
    wrongAad[0] ^= std::byte{0x01};
    expectAuthFailed(aesGcmOpen(key(v.key), nonce(v.iv), wrongAad, wire));
    expectAuthFailed(aesGcmOpen(key(v.key), nonce(v.iv), {}, wire));
    // Truncated: shorter than a tag, and with the tag cut.
    expectAuthFailed(aesGcmOpen(key(v.key), nonce(v.iv), aad, std::span(wire).first(15)));
    expectAuthFailed(
        aesGcmOpen(key(v.key), nonce(v.iv), aad, std::span(wire).first(wire.size() - 1)));
}

TEST_F(AesGcm, RoundTripWithRandomKeyAndNonce) {
    const Aes256Key k = Aes256Key::random();
    const GcmNonce n = gcmRandomNonce();
    const auto plaintext = hex("000102030405060708090a0b0c0d0e0f");
    const auto aad = hex("01020304");
    auto sealed = aesGcmSeal(k, n, aad, plaintext);
    ASSERT_TRUE(sealed);
    EXPECT_EQ(sealed->size(), plaintext.size() + gcmTagSize);
    auto opened = aesGcmOpen(k, n, aad, *sealed);
    ASSERT_TRUE(opened);
    EXPECT_EQ(*opened, plaintext);
}

TEST_F(AesGcm, RefusesOversizedInput) {
    const Aes256Key k = Aes256Key::random();
    const std::vector<std::byte> big(gcmMaxDataSize + 1);
    auto sealed = aesGcmSeal(k, gcmRandomNonce(), {}, big);
    ASSERT_FALSE(sealed);
    EXPECT_EQ(sealed.error().code, ErrorCode::InternalUnexpected);
    const std::vector<std::byte> bigAad(gcmMaxAadSize + 1);
    EXPECT_FALSE(aesGcmSeal(k, gcmRandomNonce(), bigAad, {}));
}

TEST(GcmNonce, RandomNoncesDiffer) { EXPECT_NE(gcmRandomNonce(), gcmRandomNonce()); }

TEST(Aes256Key, RandomCloneEqualsAndMovedFromIsZeroed) {
    Aes256Key a = Aes256Key::random();
    const Aes256Key b = Aes256Key::random();
    EXPECT_FALSE(a.isZero());
    EXPECT_FALSE(a.equals(b));
    const Aes256Key copy = a.clone();
    EXPECT_TRUE(a.equals(copy));
    Aes256Key moved = std::move(a);
    EXPECT_TRUE(moved.equals(copy));
    // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move): checked on purpose
    EXPECT_TRUE(a.isZero());
    EXPECT_TRUE(Aes256Key().isZero());
}

} // namespace
} // namespace hwio::crypto
