// The read-only STICKER tools (plan 0041 step 12, ADR-0347) on the simulated PC/SC service with
// the fake STICKER: only read tools are registered, LoRaWAN keys are redacted, the key file is the
// configured one, no key material in any result.

#include "fake/fake_st25dv.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/mcp/tools/tools_context.h"
#include "tools_test_support.h"

#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <qcontainerfwd.h>
#include <qhashfunctions.h>
#include <string>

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
        m_keys = std::filesystem::path(m_dir.path().toStdString()) / "keys.csv";
        QFile file(QString::fromStdString(m_keys.string()));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("serial,name,secret_key,vendor_key\n2162190413,Front door,"
                   "000102030405060708090a0b0c0d0e0f,101112131415161718191a1b1c1d1e1f\n");
    }

    ToolsOptions options(bool withKeys = true) {
        ToolsOptions o;
        o.pcscApi = [this]() -> hwio::Result<std::shared_ptr<hwio::hw::pcsc::IPcscApi>> {
            return m_api;
        };
        if (withKeys) {
            o.stickerKeys = [this]() -> std::optional<std::filesystem::path> { return m_keys; };
        }
        return o;
    }

    NiceMock<MockDeviceProvider>& provider() { return m_provider; }

private:
    QTemporaryDir m_dir;
    std::filesystem::path m_keys;
    std::shared_ptr<hwio::hw::pcsc::FakePcscApi> m_api;
    NiceMock<MockDeviceProvider> m_provider;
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

TEST_F(StickerToolsTest, EncryptedToolsNeedTheConfiguredKeyFile) {
    Harness harness(provider(), {}, nullptr, options(false));
    auto info = harness.call(QStringLiteral("sticker_info"));
    ASSERT_TRUE(info.isError());
    EXPECT_EQ(info.errorCode(), "sticker.unknown_device");
}

} // namespace
} // namespace hwio::mcp::tools
