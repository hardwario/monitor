// KeyStore (plan 0041 step 7, ADR-0344): the Manager's 22 saved-STICKERs CSV tests
// (sticker_inventory_csv_test.dart; the 6 export-builder tests become tests of the writer, which
// is Monitor's only CSV producer) and the atomic-write tests.

#include "hwio/core/error.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"

#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef HWIO_STICKER_TEST_DATA_DIR
#error HWIO_STICKER_TEST_DATA_DIR must be defined
#endif

namespace hwio::sticker {
namespace {

constexpr std::string_view key = "abcdef0123456789abcdef0123456789";
constexpr std::string_view otherKey = "00112233445566778899aabbccddeeff";
constexpr std::string_view newKey = "fedcba9876543210fedcba9876543210";

KeyStore parsed(std::string_view text) {
    auto store = KeyStore::parse(text);
    EXPECT_TRUE(store.has_value()) << (store ? "" : store.error().message + store.error().cause);
    return std::move(*store);
}

std::string hexOf(const std::optional<crypto::SecretKey>& k) {
    return k ? k->toHexForStorage() : std::string("<none>");
}

// The keys of `serial` (a failure and empty keys when there are none).
DeviceKeys keysOf(const KeyStore& store, std::uint32_t serial) {
    auto keys = store.find(serial);
    if (!keys.has_value()) {
        ADD_FAILURE() << "no keys for " << serial;
        return {};
    }
    return std::move(*keys);
}

crypto::SecretKey keyOf(std::string_view hex) { return *crypto::SecretKey::fromHex(hex); }

class KeyStoreFileTest : public ::testing::Test {
protected:
    std::filesystem::path write(std::string_view text, std::string_view name = "keys.csv") {
        const std::filesystem::path path = std::filesystem::path(dirPath().toStdString()) / name;
        std::ofstream out(path, std::ios::binary);
        out << text;
        return path;
    }
    static std::string read(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }
    static std::vector<std::vector<std::string>> table(const std::filesystem::path& path) {
        auto records = formats::decodeCsv(read(path), 1000);
        EXPECT_TRUE(records.has_value());
        std::vector<std::vector<std::string>> out;
        for (auto& r : *records) {
            out.push_back(r.fields);
        }
        return out;
    }

    [[nodiscard]] QString dirPath() const { return m_dir.path(); }

private:
    QTemporaryDir m_dir;
};

// ---- parseSavedStickersCsv ------------------------------------------------------------------

TEST(KeyStoreParse, ParsesSerialNameAndSecretRegardlessOfColumnOrder) {
    const KeyStore store = parsed("name,secret_key,serial\nKitchen," + std::string(key) + ",123\n");
    EXPECT_TRUE(store.warnings().empty());
    EXPECT_EQ(store.size(), 1U);
    const DeviceKeys s = keysOf(store, 123);
    EXPECT_EQ(s.serial, 123U);
    EXPECT_EQ(s.name, "Kitchen");
    EXPECT_EQ(hexOf(s.secretKey), key);
    EXPECT_TRUE(s.tags.empty());
}

TEST(KeyStoreParse, BlankNameIsEmpty) {
    const KeyStore store = parsed("serial,name\n55,\n");
    EXPECT_EQ(keysOf(store, 55).name, "");
}

TEST(KeyStoreParse, ParsesOptionalVendorKeyColumn) {
    const KeyStore store = parsed("serial,name,vendor_key\n123,Kitchen," + std::string(key) + "\n");
    EXPECT_TRUE(store.warnings().empty());
    const DeviceKeys s = keysOf(store, 123);
    EXPECT_EQ(hexOf(s.vendorKey), key);
    EXPECT_FALSE(s.secretKey);
}

TEST(KeyStoreParse, ReadsAndNormalisesTags) {
    const KeyStore store = parsed("serial,tags\n10,\"b;A;a; ;c\"\n");
    EXPECT_EQ(keysOf(store, 10).tags, (std::vector<std::string>{"A", "b", "c"}));
}

TEST(KeyStoreParse, EmptyTagsCellYieldsNoTags) {
    const KeyStore store = parsed("serial,tags\n10,\n");
    EXPECT_TRUE(keysOf(store, 10).tags.empty());
}

TEST(KeyStoreParse, DropsMalformedVendorKeyButKeepsTheSticker) {
    const KeyStore store = parsed("serial,vendor_key\n55,nothex\n");
    ASSERT_TRUE(store.find(55));
    EXPECT_FALSE(keysOf(store, 55).vendorKey);
    ASSERT_EQ(store.warnings().size(), 1U);
    EXPECT_EQ(store.warnings()[0].kind, KeyStoreWarningKind::VendorKeyMalformed);
    EXPECT_EQ(store.warnings()[0].line, 2U);
}

TEST(KeyStoreParse, SkipsInvalidSerialWithWarning) {
    const KeyStore store = parsed("serial,name\nabc,Bad\n10,Good\n");
    EXPECT_EQ(store.size(), 1U);
    EXPECT_TRUE(store.find(10));
    ASSERT_EQ(store.warnings().size(), 1U);
    EXPECT_EQ(store.warnings()[0].kind, KeyStoreWarningKind::InvalidSerial);
}

TEST(KeyStoreParse, SkipsDuplicateSerialKeepingTheFirst) {
    const KeyStore store = parsed("serial,name\n10,First\n10,Second\n");
    EXPECT_EQ(keysOf(store, 10).name, "First");
    ASSERT_EQ(store.warnings().size(), 1U);
    EXPECT_EQ(store.warnings()[0].kind, KeyStoreWarningKind::DuplicateSerial);
    EXPECT_EQ(store.warnings()[0].line, 3U);
}

TEST(KeyStoreParse, DropsMalformedSecretButKeepsTheSticker) {
    const KeyStore store = parsed("serial,secret_key\n10,not-a-key\n");
    ASSERT_TRUE(store.find(10));
    EXPECT_FALSE(keysOf(store, 10).secretKey);
    ASSERT_EQ(store.warnings().size(), 1U);
    EXPECT_EQ(store.warnings()[0].kind, KeyStoreWarningKind::SecretKeyMalformed);
    // Warnings never contain key text.
    EXPECT_EQ(store.warnings()[0].reason.find("not-a-key"), std::string::npos);
}

TEST(KeyStoreParse, DropsAllZeroSecretKeyWithWarning) {
    const KeyStore store = parsed("serial,secret_key\n10," + std::string(32, '0') + "\n");
    ASSERT_TRUE(store.find(10));
    EXPECT_FALSE(keysOf(store, 10).secretKey);
    ASSERT_EQ(store.warnings().size(), 1U);
    EXPECT_EQ(store.warnings()[0].kind, KeyStoreWarningKind::SecretKeyAllZero);
}

TEST(KeyStoreParse, KeepsAllZeroVendorKey) {
    const KeyStore store = parsed("serial,vendor_key\n10," + std::string(32, '0') + "\n");
    EXPECT_EQ(hexOf(keysOf(store, 10).vendorKey), std::string(32, '0'));
    EXPECT_TRUE(store.warnings().empty());
}

TEST(KeyStoreParse, NormalisesSeparatedUpperCaseSecretKey) {
    const KeyStore store = parsed("serial,secret_key\n10,ABCDEF01 23456789 ABCDEF01 23456789\n");
    EXPECT_EQ(hexOf(keysOf(store, 10).secretKey), key);
    const KeyStore withPrefix =
        parsed("serial,secret_key\n10,0xAB:CD:EF:01-23:45:67:89:AB:CD:EF:01:23:45:67:89\n");
    EXPECT_EQ(hexOf(keysOf(withPrefix, 10).secretKey), key);
}

TEST(KeyStoreParse, IgnoresBlankLines) {
    const KeyStore store = parsed("serial,name\n\n10,A\n\n");
    EXPECT_EQ(store.size(), 1U);
    EXPECT_TRUE(store.find(10));
}

TEST(KeyStoreParse, MissingSerialColumnIsAnError) {
    const auto store = KeyStore::parse("name,secret_key\nKitchen," + std::string(key) + "\n");
    ASSERT_FALSE(store);
    EXPECT_EQ(store.error().code, ErrorCode::StickerKeysFileInvalid);
    EXPECT_NE(store.error().cause.find("Line 1"), std::string::npos);
}

TEST(KeyStoreParse, RoundTripsNameWithCommaAndKeylessRow) {
    const KeyStore store = parsed("serial,name,secret_key\r\n123,\"Wing A, room 3\"," +
                                  std::string(key) + "\r\n7,,\r\n");
    EXPECT_TRUE(store.warnings().empty());
    EXPECT_EQ(keysOf(store, 123).name, "Wing A, room 3");
    EXPECT_EQ(hexOf(keysOf(store, 123).secretKey), key);
    EXPECT_EQ(keysOf(store, 7).name, "");
    EXPECT_FALSE(keysOf(store, 7).secretKey);
}

TEST(KeyStoreParse, RoundTripsTagsOrderStable) {
    const KeyStore store = parsed("serial,name,secret_key,tags\r\n123,Front door," +
                                  std::string(key) + ",warehouse-A;installed;q3\r\n");
    EXPECT_EQ(keysOf(store, 123).tags,
              (std::vector<std::string>{"installed", "q3", "warehouse-A"}));
}

// Monitor additions to the parser.

TEST(KeyStoreParse, HeaderIsCaseInsensitiveAndBomIsSkipped) {
    const KeyStore store = parsed("\xEF\xBB\xBF Serial ,SECRET_KEY\n10," + std::string(key) + "\n");
    EXPECT_EQ(hexOf(keysOf(store, 10).secretKey), key);
}

TEST(KeyStoreParse, SerialMustBeDecimalUint32AboveZero) {
    const KeyStore store = parsed("serial\n0\n-5\n0x10\n4294967296\n4294967295\n+7\n");
    EXPECT_EQ(store.size(), 1U);
    EXPECT_TRUE(store.find(4294967295U));
    EXPECT_EQ(store.warnings().size(), 5U);
}

TEST(KeyStoreParse, UnclosedQuoteAndEmptyFileAreErrors) {
    EXPECT_EQ(KeyStore::parse("serial,name\n10,\"open\n").error().code,
              ErrorCode::StickerKeysFileInvalid);
    EXPECT_EQ(KeyStore::parse("\n\n").error().code, ErrorCode::StickerKeysFileInvalid);
}

TEST(KeyStoreParse, ManagerSampleFile) {
    auto store =
        KeyStore::load(std::filesystem::path(HWIO_STICKER_TEST_DATA_DIR) / "test-stickers.csv");
    ASSERT_TRUE(store) << store.error().message;
    EXPECT_EQ(store->size(), 10U);
    EXPECT_TRUE(store->warnings().empty());
    const DeviceKeys front = keysOf(*store, 2162165139U);
    EXPECT_EQ(front.name, "Front door");
    EXPECT_EQ(hexOf(front.secretKey), "00112233445566778899aabbccddeeff");
    EXPECT_EQ(front.tags, (std::vector<std::string>{"installed", "q3", "warehouse-a"}));
    EXPECT_EQ(keysOf(*store, 2162165141U).name, "Wing A, room 3");
    EXPECT_EQ(hexOf(keysOf(*store, 2162165144U).vendorKey), "00000000111111112222222233333333");
    EXPECT_FALSE(keysOf(*store, 2162165147U).secretKey);
    EXPECT_FALSE(store->find(1));
}

// ---- writer (the Manager's builder tests, as rewrites) ---------------------------------------

TEST_F(KeyStoreFileTest, StageWritesSerialNameSecretAndAddsPreviousColumn) {
    const auto path =
        write("serial,name,secret_key\r\n123,Kitchen," + std::string(key) + "\r\n7,,\r\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store);
    ASSERT_TRUE(store->stageNewSecret(123, keyOf(newKey)));
    EXPECT_EQ(table(path), (std::vector<std::vector<std::string>>{
                               {"serial", "name", "secret_key", "previous_secret_key"},
                               {"123", "Kitchen", std::string(newKey), std::string(key)},
                               {"7", "", "", ""},
                           }));
    EXPECT_NE(read(path).find("\r\n"), std::string::npos); // CRLF kept
}

TEST_F(KeyStoreFileTest, WriterQuotesNameContainingComma) {
    const auto path =
        write("serial,name,secret_key\n1,\"Wing A, room 3\"," + std::string(key) + "\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(1, keyOf(newKey)));
    EXPECT_NE(read(path).find("\"Wing A, room 3\""), std::string::npos);
    EXPECT_EQ(read(path).find("\r\n"), std::string::npos); // LF kept
}

TEST_F(KeyStoreFileTest, WriterKeepsVendorKeyColumn) {
    const auto path = write("serial,name,secret_key,vendor_key\n123,Kitchen," + std::string(key) +
                            "," + std::string(otherKey) + "\n7,,,\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(123, keyOf(newKey)));
    EXPECT_EQ(table(path),
              (std::vector<std::vector<std::string>>{
                  {"serial", "name", "secret_key", "vendor_key", "previous_secret_key"},
                  {"123", "Kitchen", std::string(newKey), std::string(otherKey), std::string(key)},
                  {"7", "", "", "", ""},
              }));
    EXPECT_EQ(hexOf(keysOf(*store, 123).vendorKey), otherKey);
}

TEST_F(KeyStoreFileTest, WriterKeepsTagsCellVerbatim) {
    const auto path =
        write("serial,name,secret_key,tags\n123,Kitchen," + std::string(key) + ",b;a\n7,,,\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(123, keyOf(newKey)));
    EXPECT_EQ(table(path)[1][3], "b;a");
}

TEST_F(KeyStoreFileTest, WriterKeepsColumnOrderWithTagsLast) {
    const auto path = write("serial,name,secret_key,vendor_key,tags,previous_secret_key\n123,," +
                            std::string(key) + "," + std::string(key) + ",q3,\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(123, keyOf(newKey)));
    const auto rows = table(path);
    EXPECT_EQ(rows[0], (std::vector<std::string>{"serial", "name", "secret_key", "vendor_key",
                                                 "tags", "previous_secret_key"}));
    EXPECT_EQ(rows[1][4], "q3");
}

TEST_F(KeyStoreFileTest, WriterAddsNoTagsColumn) {
    const auto path = write("serial,name,secret_key\n1,," + std::string(key) + "\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(1, keyOf(newKey)));
    EXPECT_EQ(table(path)[0],
              (std::vector<std::string>{"serial", "name", "secret_key", "previous_secret_key"}));
}

// ---- staging, atomic writes ------------------------------------------------------------------

TEST_F(KeyStoreFileTest, CrashBetweenStageAndCommitKeepsBothKeys) {
    const auto path = write("serial,secret_key\n10," + std::string(key) + "\n");
    {
        auto store = KeyStore::load(path);
        ASSERT_TRUE(store->stageNewSecret(10, keyOf(newKey)));
        // The process "crashes" here: the store is dropped before commitNewSecret.
    }
    auto reloaded = KeyStore::load(path);
    ASSERT_TRUE(reloaded);
    EXPECT_EQ(hexOf(keysOf(*reloaded, 10).secretKey), newKey);
    EXPECT_EQ(hexOf(keysOf(*reloaded, 10).previousSecretKey), key);
}

TEST_F(KeyStoreFileTest, CommitClearsPreviousKeepsColumn) {
    const auto path =
        write("serial,secret_key\n10," + std::string(key) + "\n11," + std::string(otherKey) + "\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(10, keyOf(newKey)));
    ASSERT_TRUE(store->commitNewSecret(10));
    EXPECT_FALSE(keysOf(*store, 10).previousSecretKey);
    EXPECT_EQ(hexOf(keysOf(*store, 10).secretKey), newKey);
    EXPECT_EQ(table(path)[0],
              (std::vector<std::string>{"serial", "secret_key", "previous_secret_key"}));
    EXPECT_EQ(table(path)[1], (std::vector<std::string>{"10", std::string(newKey), ""}));
    // Commit without a staged change writes nothing.
    const std::string before = read(path);
    ASSERT_TRUE(store->commitNewSecret(11));
    EXPECT_EQ(read(path), before);
}

TEST_F(KeyStoreFileTest, RollbackRestoresPreviousKey) {
    const auto path = write("serial,secret_key\n10," + std::string(key) + "\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(10, keyOf(newKey)));
    ASSERT_TRUE(store->rollbackNewSecret(10));
    EXPECT_EQ(hexOf(keysOf(*store, 10).secretKey), key);
    EXPECT_FALSE(keysOf(*store, 10).previousSecretKey);
}

TEST_F(KeyStoreFileTest, StagingTwiceIsRefused) {
    const auto path = write("serial,secret_key\n10," + std::string(key) + "\n");
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(10, keyOf(newKey)));
    const auto again = store->stageNewSecret(10, keyOf(otherKey));
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_EQ(hexOf(keysOf(KeyStore::load(path).value(), 10).previousSecretKey), key);
}

TEST_F(KeyStoreFileTest, UnknownSerialIsUnknownDevice) {
    const auto path = write("serial,secret_key\n10," + std::string(key) + "\n");
    auto store = KeyStore::load(path);
    EXPECT_EQ(store->stageNewSecret(99, keyOf(newKey)).error().code,
              ErrorCode::StickerUnknownDevice);
}

TEST_F(KeyStoreFileTest, BackupHoldsTheFileBeforeTheChange) {
    const std::string original = "serial,secret_key\n10," + std::string(key) + "\n";
    const auto path = write(original);
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(10, keyOf(newKey)));
    auto backup = path;
    backup += ".bak";
    EXPECT_EQ(read(backup), original);
}

TEST_F(KeyStoreFileTest, UnknownColumnsRowOrderBlankLinesAndOtherRowsArePreserved) {
    const std::string original = "Note,SERIAL,Secret_Key,owner\n"
                                 "first,30,,alice\n"
                                 "\n"
                                 "second,10," +
                                 std::string(key) +
                                 ",\"bob, jr\"\n"
                                 "bad,abc,,x\n"
                                 "third,20,0X" +
                                 std::string(otherKey) + ",carol\n";
    const auto path = write(original);
    auto store = KeyStore::load(path);
    ASSERT_TRUE(store->stageNewSecret(10, keyOf(newKey)));
    EXPECT_EQ(read(path), "Note,SERIAL,Secret_Key,owner,previous_secret_key\n"
                          "first,30,,alice,\n"
                          "\n"
                          "second,10," +
                              std::string(newKey) + ",\"bob, jr\"," + std::string(key) +
                              "\n"
                              "bad,abc,,x,\n"
                              "third,20," +
                              std::string(otherKey) + ",carol,\n");
}

TEST_F(KeyStoreFileTest, EditsSinceLoadAreKept) {
    const auto path = write("serial,secret_key\n10," + std::string(key) + "\n");
    auto store = KeyStore::load(path);
    write("serial,secret_key\n10," + std::string(key) + "\n11," + std::string(otherKey) + "\n");
    ASSERT_TRUE(store->stageNewSecret(10, keyOf(newKey)));
    EXPECT_EQ(store->size(), 2U);
    EXPECT_EQ(hexOf(keysOf(KeyStore::load(path).value(), 11).secretKey), otherKey);
}

TEST_F(KeyStoreFileTest, UnwritableDirectoryFailsAndLeavesTheFileUnchanged) {
    const std::string original = "serial,secret_key\n10," + std::string(key) + "\n";
    const auto path = write(original);
    auto store = KeyStore::load(path);
    QFile::setPermissions(dirPath(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    if (QFileInfo(dirPath()).isWritable()) {
        QFile::setPermissions(dirPath(), QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                             QFileDevice::ExeOwner);
        GTEST_SKIP() << "the directory stays writable (running as root?)";
    }
    const auto result = store->stageNewSecret(10, keyOf(newKey));
    QFile::setPermissions(dirPath(),
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::StickerKeysWriteFailed);
    EXPECT_EQ(read(path), original);
    EXPECT_EQ(hexOf(keysOf(*store, 10).secretKey), key);
    // No key text in the error.
    EXPECT_EQ(result.error().detail.find(std::string(newKey)), std::string::npos);
}

TEST_F(KeyStoreFileTest, FileOverSixteenMebibytesIsInvalid) {
    std::string text = "serial,name\n1,";
    text += std::string(KeyStore::maxFileSize, 'x');
    const auto store = KeyStore::load(write(text));
    ASSERT_FALSE(store);
    EXPECT_EQ(store.error().code, ErrorCode::StickerKeysFileInvalid);
}

TEST_F(KeyStoreFileTest, MoreThanMaxRowsIsInvalid) {
    std::ostringstream text;
    text << "serial\n";
    for (std::uint32_t i = 1; i <= KeyStore::maxRows + 1; ++i) {
        text << i << '\n';
    }
    const auto store = KeyStore::load(write(text.str()));
    ASSERT_FALSE(store);
    EXPECT_EQ(store.error().code, ErrorCode::StickerKeysFileInvalid);

    std::ostringstream exact;
    exact << "serial\n";
    for (std::uint32_t i = 1; i <= KeyStore::maxRows; ++i) {
        exact << i << '\n';
    }
    const auto ok = KeyStore::load(write(exact.str(), "exact.csv"));
    ASSERT_TRUE(ok);
    EXPECT_EQ(ok->size(), KeyStore::maxRows);
}

TEST_F(KeyStoreFileTest, MissingFileIsFileNotFound) {
    const auto store = KeyStore::load(std::filesystem::path(dirPath().toStdString()) / "none.csv");
    ASSERT_FALSE(store);
    EXPECT_EQ(store.error().code, ErrorCode::IoFileNotFound);
}

} // namespace
} // namespace hwio::sticker
