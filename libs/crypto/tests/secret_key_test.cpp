// SecretKey parsing, generation and zeroising (ADR-0344).

#include "hwio/core/error.h"
#include "hwio/crypto/secret_key.h"

#include <gtest/gtest.h>

#include <utility>

namespace hwio::crypto {
namespace {

TEST(SecretKey, ParsesTheToleratedForms) {
    constexpr const char* expected = "000102030405060708090a0b0c0d0e0f";
    for (const char* text :
         {"000102030405060708090a0b0c0d0e0f", "0x000102030405060708090A0B0C0D0E0F",
          "00 01 02 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f",
          "00:01:02:03:04:05:06:07:08:09:0a:0b:0c:0d:0e:0f",
          "00010203-04050607-08090a0b-0c0d0e0f"}) {
        auto key = SecretKey::fromHex(text);
        ASSERT_TRUE(key) << text;
        EXPECT_EQ(key->toHexForStorage(), expected);
    }
}

TEST(SecretKey, RejectsBadKeysWithoutQuotingThem) {
    for (const char* text :
         {"", "0001", "000102030405060708090a0b0c0d0e0f00", "zz0102030405060708090a0b0c0d0e0f"}) {
        auto key = SecretKey::fromHex(text);
        ASSERT_FALSE(key) << text;
        EXPECT_EQ(key.error().code, ErrorCode::UsageInvalidArgument);
        EXPECT_EQ(key.error().detail.find("0001"), std::string::npos);
    }
}

TEST(SecretKey, RandomKeysDifferAndAreNotZero) {
    const SecretKey a = SecretKey::random();
    const SecretKey b = SecretKey::random();
    EXPECT_FALSE(a.isZero());
    EXPECT_FALSE(a.equals(b));
    EXPECT_TRUE(a.equals(a.clone()));
}

TEST(SecretKey, MovedFromKeyIsZeroed) {
    SecretKey a = *SecretKey::fromHex("ffffffffffffffffffffffffffffffff");
    SecretKey b = std::move(a);
    EXPECT_FALSE(b.isZero());
    // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move): checked on purpose
    EXPECT_TRUE(a.isZero());
    EXPECT_TRUE(SecretKey().isZero());
}

} // namespace
} // namespace hwio::crypto
