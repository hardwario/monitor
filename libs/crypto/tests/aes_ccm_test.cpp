// AES-128-CCM against the firmware golden vectors (sticker-firmware df27e86,
// tests/nfc_crypto/src/main.c) and the Manager vectors (docs/mailbox.md §4.4).

#include "hwio/core/error.h"
#include "hwio/crypto/aes_ccm.h"
#include "hwio/crypto/crypto_library.h"
#include "hwio/crypto/secret_key.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>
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

SecretKey key(std::string_view text) { return *SecretKey::fromHex(text); }

// Wire = header (8 B) ‖ CCM(plaintext) ‖ tag; nonce = header ‖ dir; AAD = header.
std::vector<std::byte> seal(const SecretKey& k, std::span<const std::byte> header, std::byte dir,
                            std::span<const std::byte> plaintext) {
    std::array<std::byte, ccmNonceSize> nonce{};
    std::ranges::copy(header, nonce.begin());
    nonce[8] = dir;
    auto sealed = aesCcmSeal(k, nonce, header, plaintext);
    EXPECT_TRUE(sealed) << (sealed ? "" : sealed.error().detail);
    std::vector<std::byte> wire(header.begin(), header.end());
    if (sealed) {
        wire.insert(wire.end(), sealed->begin(), sealed->end());
    }
    return wire;
}

constexpr std::string_view ownerKey = "000102030405060708090a0b0c0d0e0f";
constexpr std::string_view vendorKey = "101112131415161718191a1b1c1d1e1f";

class AesCcm : public ::testing::Test {
protected:
    void SetUp() override {
        if (!CryptoLibrary::instance()) {
            GTEST_SKIP() << "libcrypto 3 is not installed";
        }
    }
};

TEST_F(AesCcm, FirmwareRequestVector) {
    const auto header = hex("0000000000000001");
    EXPECT_EQ(seal(key(ownerKey), header, std::byte{0}, hex("010801220a")),
              hex("00000000000000019e91d455b31b7eb34212a122abc064170eed1ed238"));
}

TEST_F(AesCcm, FirmwareResponseVector) {
    const auto header = hex("0000000000000001");
    EXPECT_EQ(seal(key(ownerKey), header, std::byte{1}, hex("0108011200")),
              hex("0000000000000001d67a6dd3cce76a8bae20443086737ea584e195dfa0"));
}

TEST_F(AesCcm, FirmwareVendorVector) {
    const auto header = hex("0000000000000001");
    EXPECT_EQ(seal(key(vendorKey), header, std::byte{0},
                   hex("010801d201120a10abababababababababababababababab")),
              hex("0000000000000001ee1ffd295e8201868ec3520156a2fec3ff856bcbdd327b929c9487fe1fd"
                  "db3487c5ccc7473eafc5d"));
}

TEST_F(AesCcm, ManagerMailboxVectors) {
    const SecretKey k = key(ownerKey);
    EXPECT_EQ(seal(k, hex("0000000000000001"), std::byte{0}, hex("08012200")),
              hex("00000000000000019798f777cd12b7b425c5893eb72a63479ec93ec8"));
    EXPECT_EQ(seal(k, hex("0000000000000002"), std::byte{0}, hex("08022200")),
              hex("0000000000000002a74df0cb60de2c4225f8dd4459690b9125da17ec"));
    EXPECT_EQ(seal(k, hex("0000000000000001"), std::byte{0}, hex("08013200")),
              hex("00000000000000019798e777424a9f4ff48ecc4bde43a43564b14f84"));
    EXPECT_EQ(seal(k, hex("0000000000000002"), std::byte{0}, hex("08023a00")),
              hex("0000000000000002a74de8cb01a98c6fc3706b64ccf2cf0abd7d2de9"));
    EXPECT_EQ(seal(k, hex("000000000000002a"), std::byte{0}, hex("0803ca0100")),
              hex("000000000000002a9dde13b60bcedbdf6d9334fdd6e834debd7dab66e0"));
    EXPECT_EQ(seal(key(vendorKey), hex("0000000000000003"), std::byte{0}, hex("08032200")),
              hex("0000000000000003548d0343ec24ecb0eaeadfa4b80aa2b4c35a5376"));
}

TEST_F(AesCcm, OpenRoundTripAndTamper) {
    const SecretKey k = key(ownerKey);
    const auto header = hex("0000000000000001");
    std::array<std::byte, ccmNonceSize> nonce{};
    std::ranges::copy(header, nonce.begin());
    nonce[8] = std::byte{1};
    const auto wire = hex("d67a6dd3cce76a8bae20443086737ea584e195dfa0");
    auto opened = aesCcmOpen(k, nonce, header, wire);
    ASSERT_TRUE(opened) << opened.error().detail;
    EXPECT_EQ(*opened, hex("0108011200"));

    auto tampered = wire;
    tampered[2] ^= std::byte{0x01};
    auto bad = aesCcmOpen(k, nonce, header, tampered);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, ErrorCode::CryptoAuthFailed);

    auto wrongKey = aesCcmOpen(key(vendorKey), nonce, header, wire);
    ASSERT_FALSE(wrongKey);
    EXPECT_EQ(wrongKey.error().code, ErrorCode::CryptoAuthFailed);

    // Direction separation: the request direction does not open a response.
    nonce[8] = std::byte{0};
    EXPECT_FALSE(aesCcmOpen(k, nonce, header, wire));

    // AAD binding.
    nonce[8] = std::byte{1};
    auto badAad = header;
    badAad[7] ^= std::byte{0x01};
    EXPECT_FALSE(aesCcmOpen(k, nonce, badAad, wire));

    // Too short to carry a tag.
    EXPECT_FALSE(aesCcmOpen(k, nonce, header, std::span(wire).first(16)));
}

TEST(CryptoLibrary, MissingLibraryIsADependencyError) {
    auto library = CryptoLibrary::load("/nonexistent/libcrypto.so.3");
    ASSERT_FALSE(library);
    EXPECT_EQ(library.error().code, ErrorCode::DependencyCryptoNotFound);
}

TEST(CryptoLibrary, ReportsVersion3) {
    auto library = CryptoLibrary::instance();
    if (!library) {
        GTEST_SKIP() << "libcrypto 3 is not installed";
    }
    EXPECT_GE((*library)->versionNumber(), 0x30000000U);
    EXPECT_TRUE((*library)->versionText().starts_with("3."));
}

} // namespace
} // namespace hwio::crypto
