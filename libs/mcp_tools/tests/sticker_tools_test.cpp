// The read-only STICKER tools (plan 0041 step 12, ADR-0347) on the simulated PC/SC service with
// the fake STICKER: only read tools are registered, LoRaWAN keys are redacted, the keys come from
// the database of saved STICKERs (plan 0068, ADR-0466: lookup and recordRead only - a temporary
// database with the fake keychain), no key material and no database content in any result.

#include "fake/fake_keychain.h"
#include "fake/fake_st25dv.h"
#include "hwio/core/result.h"
#include "hwio/crypto/crypto_library.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/mcp/tools/tools_context.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"
#include "tools_test_support.h"

#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringLiteral>
#include <QTemporaryDir>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <qcontainerfwd.h>
#include <qhashfunctions.h>
#include <string>
#include <utility>

namespace hwio::mcp::tools {
namespace {

using test::Harness;
using test::MockDeviceProvider;
using ::testing::NiceMock;

constexpr const char* reader = "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] 00 00";

class StickerToolsTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_api = std::make_shared<hwio::hw::pcsc::FakePcscApi>();
        m_api->addReader(reader);
        m_api->setTag(reader, std::make_shared<hwio::sticker::fake::FakeSt25dv>());
        if (!hwio::crypto::CryptoLibrary::instance()) {
            GTEST_SKIP() << "libcrypto 3 is not installed";
        }
        hwio::stickerdb::StickerDatabaseHost::Options host;
        host.open = [directory = std::filesystem::path(m_dir.path().toStdString()) / "stickers"] {
            hwio::stickerdb::StickerDatabase::Options db;
            db.directory = directory;
            db.keychain = std::make_unique<hwio::stickerdb::FakeKeychain>(
                std::make_shared<hwio::stickerdb::FakeKeychainStore>());
            return hwio::stickerdb::StickerDatabase::open(std::move(db));
        };
        m_host = std::make_unique<hwio::stickerdb::StickerDatabaseHost>(std::move(host));
    }

    // The fake STICKER's keys, name and a tag saved in the database.
    void saveKeys() {
        auto saved = hwio::stickerdb::takeResult(
            m_host->run<void>([](hwio::stickerdb::StickerDatabase& db) -> hwio::Status {
                hwio::stickerdb::NewSticker sticker;
                sticker.serial = 2162190413;
                sticker.name = "Front door";
                sticker.tags = {"warehouse-7"};
                if (auto added = db.add(sticker).get(); !added) {
                    return added;
                }
                return db
                    .setKeys(2162190413,
                             *hwio::crypto::SecretKey::fromHex("000102030405060708090a0b0c0d0e0f"),
                             *hwio::crypto::SecretKey::fromHex("101112131415161718191a1b1c1d1e1f"))
                    .get();
            }));
        ASSERT_TRUE(saved) << saved.error().detail;
    }

    ToolsOptions options(bool withDatabase = true) {
        ToolsOptions o;
        o.pcscApi = [this]() -> hwio::Result<std::shared_ptr<hwio::hw::pcsc::IPcscApi>> {
            return m_api;
        };
        if (withDatabase) {
            hwio::stickerdb::StickerDatabaseHost* host = m_host.get();
            o.stickers = std::make_shared<StickerKeyAccess>(StickerKeyAccess{
                .findKeys = [host](std::uint32_t serial) { return host->findKeys(serial); },
                .recordRead =
                    [this, host](const hwio::sticker::proto::BasicInfo& basic) {
                        ++m_recorded;
                        (void)host->recordRead(basic.serialNumber, basic, std::nullopt);
                    }});
        }
        return o;
    }

    // The saved row of the fake STICKER (nullopt when it is not saved).
    std::optional<hwio::stickerdb::StickerSummary> savedRow() {
        auto row =
            hwio::stickerdb::takeResult(m_host->run<std::optional<hwio::stickerdb::StickerSummary>>(
                [](hwio::stickerdb::StickerDatabase& db) { return db.find(2162190413).get(); }));
        return row ? *row : std::nullopt;
    }

    [[nodiscard]] int recorded() const { return m_recorded; }
    NiceMock<MockDeviceProvider>& provider() { return m_provider; }

private:
    QTemporaryDir m_dir;
    std::shared_ptr<hwio::hw::pcsc::FakePcscApi> m_api;
    NiceMock<MockDeviceProvider> m_provider;
    std::unique_ptr<hwio::stickerdb::StickerDatabaseHost> m_host;
    int m_recorded = 0;
};

TEST_F(StickerToolsTest, OnlyReadOnlyStickerToolsAreRegistered) {
    Harness harness(provider(), {}, nullptr, options());
    ASSERT_TRUE(harness.registered);
    const QJsonObject list = harness.rpc(QStringLiteral("tools/list"));
    QStringList names;
    for (const QJsonValue tool :
         list.value(QStringLiteral("result")).toObject().value(QStringLiteral("tools")).toArray()) {
        const QJsonObject t = tool.toObject();
        const QString name = t.value(QStringLiteral("name")).toString();
        if (name.startsWith(QStringLiteral("sticker_")) ||
            name.startsWith(QStringLiteral("nfc_"))) {
            names.append(name);
            EXPECT_TRUE(t.value(QStringLiteral("annotations"))
                            .toObject()
                            .value(QStringLiteral("readOnlyHint"))
                            .toBool())
                << name.toStdString();
        }
    }
    names.sort();
    EXPECT_EQ(names,
              (QStringList{QStringLiteral("nfc_list_readers"), QStringLiteral("sticker_basic_info"),
                           QStringLiteral("sticker_config"), QStringLiteral("sticker_history"),
                           QStringLiteral("sticker_info"), QStringLiteral("sticker_radio_state")}));
}

TEST_F(StickerToolsTest, ListReadersAndBasicInfo) {
    Harness harness(provider(), {}, nullptr, options(false));
    auto readers = harness.call(QStringLiteral("nfc_list_readers"));
    ASSERT_FALSE(readers.isError()) << readers.errorCode();
    EXPECT_EQ(readers.structured().value(QStringLiteral("readers")).toArray().size(), 1);
    auto basic = harness.call(QStringLiteral("sticker_basic_info"));
    ASSERT_FALSE(basic.isError()) << basic.errorCode() << basic.errorDetail();
    EXPECT_EQ(basic.structured().value(QStringLiteral("serial")).toInteger(), 2162190413);
    EXPECT_EQ(basic.structured().value(QStringLiteral("device")).toString().toStdString(),
              std::string("nfc:") + reader + "/2162190413");
}

TEST_F(StickerToolsTest, ConfigRedactsTheLorawanKeys) {
    saveKeys();
    Harness harness(provider(), {}, nullptr, options());
    auto config = harness.call(QStringLiteral("sticker_config"));
    ASSERT_FALSE(config.isError()) << config.errorCode() << config.errorDetail();
    const QJsonObject lorawan = config.structured()
                                    .value(QStringLiteral("config"))
                                    .toObject()
                                    .value(QStringLiteral("lorawan"))
                                    .toObject();
    EXPECT_EQ(lorawan.value(QStringLiteral("lrw_nwkkey")).toString(), QStringLiteral("<redacted>"));
    EXPECT_EQ(lorawan.value(QStringLiteral("radio_appkey")).toString(),
              QStringLiteral("<redacted>"));
    EXPECT_EQ(lorawan.value(QStringLiteral("radio_deveui")).toString(),
              QStringLiteral("0011223344556677"));
    const QByteArray text = QJsonDocument(config.result()).toJson();
    EXPECT_FALSE(text.contains("2b7e151628aed2a6abf7158809cf4f3c")); // the fake's LoRaWAN key
    EXPECT_FALSE(text.contains("000102030405060708090a0b0c0d0e0f")); // the secret key
}

TEST_F(StickerToolsTest, InfoRadioAndHistory) {
    saveKeys();
    Harness harness(provider(), {}, nullptr, options());
    auto info = harness.call(QStringLiteral("sticker_info"));
    ASSERT_FALSE(info.isError()) << info.errorCode();
    EXPECT_EQ(info.structured().value(QStringLiteral("batteryMv")).toInt(), 3012);
    auto radio = harness.call(QStringLiteral("sticker_radio_state"));
    ASSERT_FALSE(radio.isError()) << radio.errorCode();
    EXPECT_EQ(radio.structured()
                  .value(QStringLiteral("radio"))
                  .toObject()
                  .value(QStringLiteral("dl_rssi"))
                  .toInt(),
              -97);
    auto history = harness.call(QStringLiteral("sticker_history"), test::args({{"max_pages", 2}}));
    ASSERT_FALSE(history.isError()) << history.errorCode();
    EXPECT_EQ(history.structured().value(QStringLiteral("pages")).toArray().size(), 2);
    EXPECT_TRUE(history.structured().value(QStringLiteral("has_more")).toBool());
}

TEST_F(StickerToolsTest, EncryptedToolsNeedASavedKey) {
    {
        Harness harness(provider(), {}, nullptr, options(false));
        auto info = harness.call(QStringLiteral("sticker_info"));
        ASSERT_TRUE(info.isError());
        EXPECT_EQ(info.errorCode(), "sticker.unknown_device");
    }
    // The database knows the STICKER only from a read, without a key (D23).
    Harness harness(provider(), {}, nullptr, options());
    auto info = harness.call(QStringLiteral("sticker_info"));
    ASSERT_TRUE(info.isError());
    EXPECT_EQ(info.errorCode(), "sticker.unknown_device");
    EXPECT_EQ(recorded(), 1);
    const auto row = savedRow();
    EXPECT_TRUE(row);
    EXPECT_EQ(row.value_or(hwio::stickerdb::StickerSummary{}).firmware, "2.0.0");
}

// Plan 0068 (ADR-0466, amends ADR-0347): the tools look keys up and record the read; no tool or
// resource lists, reads or changes the database, and no reply carries its content or a key.
TEST_F(StickerToolsTest, NoToolResourceOrReplyExposesTheDatabase) {
    saveKeys();
    Harness harness(provider(), {}, nullptr, options());
    const QJsonObject tools = harness.rpc(QStringLiteral("tools/list"));
    const QJsonObject resources = harness.rpc(QStringLiteral("resources/list"));
    const QJsonObject templates = harness.rpc(QStringLiteral("resources/templates/list"));
    const QJsonObject prompts = harness.rpc(QStringLiteral("prompts/list"));
    for (const QJsonObject& listing : {tools, resources, templates, prompts}) {
        const QByteArray text = QJsonDocument(listing).toJson().toLower();
        for (const char* word : {"saved sticker", "sticker_db", "stickerdb", "database", "import",
                                 "export", "secret_key", "vendor_key"}) {
            EXPECT_FALSE(text.contains(word)) << word;
        }
    }
    QByteArray replies;
    for (const char* tool : {"nfc_list_readers", "sticker_basic_info", "sticker_info",
                             "sticker_config", "sticker_radio_state", "sticker_history"}) {
        auto result = harness.call(QString::fromLatin1(tool));
        ASSERT_FALSE(result.isError()) << tool << " " << result.errorCode();
        replies += QJsonDocument(result.result()).toJson();
    }
    EXPECT_EQ(recorded(), 5); // every tool but the reader list opened the STICKER
    for (const char* secret :
         {"000102030405060708090a0b0c0d0e0f", "101112131415161718191a1b1c1d1e1f",
          "AAECAwQFBgcICQoLDA0ODw", "Front door", "warehouse-7", "keyState", "key_state",
          "lastSeen", "last_seen", "firstSeen", "databaseId", "lastResult"}) {
        EXPECT_FALSE(replies.contains(secret)) << secret;
    }
}

} // namespace
} // namespace hwio::mcp::tools
