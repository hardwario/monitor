// StickerSession on the simulated PC/SC service with the fake STICKER (plan 0041 step 9): open,
// operations through the worker, registry limits (one session per reader), close.

#include "fake/fake_st25dv.h"
#include "hwio/core/error.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/device/session_key.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"

#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace hwio::device {
namespace {

using namespace std::chrono_literals;

constexpr const char* reader = "ACS ACR1552 1S CL Reader PICC 00 00";

class StickerSessionTest : public ::testing::Test {
protected:
    void SetUp() override {
        RegistryOptions options;
        options.instanceRoot = std::filesystem::path(m_dir.path().toStdString()) / "jlink";
        options.lockDirectory = std::filesystem::path(m_dir.path().toStdString()) / "locks";
        options.consoleDirectory = std::filesystem::path(m_dir.path().toStdString()) / "console";
        m_registry = std::make_unique<SessionRegistry>(options);
        m_api = std::make_shared<hw::pcsc::FakePcscApi>();
        m_api->addReader(reader);
        sticker::fake::FakeStickerOptions tagOptions;
        tagOptions.rebootReads = 5;
        m_tag = std::make_shared<sticker::fake::FakeSt25dv>(tagOptions);
        m_api->setTag(reader, m_tag);
    }

    std::unique_ptr<StickerSession> create(std::optional<std::uint32_t> serial = std::nullopt) {
        auto session =
            StickerSession::create(*m_registry, StickerSession::Options{.api = m_api,
                                                                        .reader = reader,
                                                                        .profile = nullptr,
                                                                        .tagWait = 2s,
                                                                        .expectedSerial = serial});
        EXPECT_TRUE(session) << (session ? "" : session.error().detail);
        return session ? std::move(*session) : nullptr;
    }

    SessionRegistry& registry() { return *m_registry; }
    std::shared_ptr<hw::pcsc::FakePcscApi>& api() { return m_api; }
    std::shared_ptr<sticker::fake::FakeSt25dv>& tag() { return m_tag; }

private:
    QTemporaryDir m_dir;
    std::unique_ptr<SessionRegistry> m_registry;
    std::shared_ptr<hw::pcsc::FakePcscApi> m_api;
    std::shared_ptr<sticker::fake::FakeSt25dv> m_tag;
};

TEST_F(StickerSessionTest, OpensAndRunsOperations) {
    auto session = create();
    ASSERT_NE(session, nullptr);
    auto basic = session->open().get();
    ASSERT_TRUE(basic) << basic.error().detail;
    EXPECT_EQ(basic->serialNumber, 2162190413U);
    EXPECT_EQ(session->key().serial, 2162190413U);
    auto info = session
                    ->run<sticker::proto::Info>("info",
                                                [](sticker::StickerClient& client) {
                                                    client.setOwnerKey(*crypto::SecretKey::fromHex(
                                                        "000102030405060708090a0b0c0d0e0f"));
                                                    return client.info();
                                                })
                    .get();
    ASSERT_TRUE(info) << info.error().detail;
    EXPECT_EQ(info->serialNumber, 2162190413U);
    session->close();
    EXPECT_FALSE(tag()->mbEn());
    EXPECT_EQ(registry().stickerSessionCount(), 0U);
    EXPECT_EQ(api()->openCards(), 0);
}

TEST_F(StickerSessionTest, OneSessionPerReader) {
    auto first = create();
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(registry().stickerSessionFor(reader), first.get());
    auto second =
        StickerSession::create(registry(), StickerSession::Options{.api = api(),
                                                                   .reader = reader,
                                                                   .profile = nullptr,
                                                                   .tagWait = 1s,
                                                                   .expectedSerial = std::nullopt});
    ASSERT_FALSE(second);
    EXPECT_EQ(second.error().code, ErrorCode::NfcReaderInUse);
    EXPECT_TRUE(registry().checkAvailable(
        std::optional<SessionKey>(NfcKey{.reader = "other", .serial = 0})));
}

TEST_F(StickerSessionTest, AnotherSerialIsRefused) {
    auto session = create(1234U);
    ASSERT_NE(session, nullptr);
    auto basic = session->open().get();
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::NfcTagLost);
}

TEST_F(StickerSessionTest, OperationBeforeOpenFails) {
    auto session = create();
    ASSERT_NE(session, nullptr);
    auto result = session
                      ->run<sticker::proto::BasicInfo>(
                          "basic", [](sticker::StickerClient& c) { return c.basicInfo(); })
                      .get();
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::NfcTagLost);
}

TEST_F(StickerSessionTest, NoTagTimesOut) {
    api()->setTag(reader, nullptr);
    auto session = create();
    ASSERT_NE(session, nullptr);
    auto basic = session->open().get();
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::NfcNoTag);
}

TEST_F(StickerSessionTest, RestartingCommandComesBackOverPcsc) {
    auto session = create();
    ASSERT_NE(session, nullptr);
    ASSERT_TRUE(session->open().get());
    auto restart =
        session
            ->run<sticker::RestartResult>("reboot",
                                          [](sticker::StickerClient& client) {
                                              client.setOwnerKey(*crypto::SecretKey::fromHex(
                                                  "000102030405060708090a0b0c0d0e0f"));
                                              return client.reboot();
                                          })
            .get();
    ASSERT_TRUE(restart) << restart.error().detail;
    EXPECT_TRUE(restart->backOnline) << (restart->waitError ? restart->waitError->detail : "");
    EXPECT_EQ(tag()->restarts(), 1);
    EXPECT_GE(api()->fieldCycles(), 1);
}

} // namespace
} // namespace hwio::device
