// StickerSession on the simulated PC/SC service with the fake STICKER (plan 0041 step 9): open,
// operations through the worker, registry limits (one session per reader), close.

#include "fake/fake_st25dv.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/device/session_key.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QObject>
#include <QString>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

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
                                                                        .expectedSerial = serial,
                                                                        .onStateChanged = {}});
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
                                                                   .expectedSerial = std::nullopt,
                                                                   .onStateChanged = {}});
    ASSERT_FALSE(second);
    EXPECT_EQ(second.error().code, ErrorCode::NfcReaderInUse);
    EXPECT_TRUE(registry().checkAvailable(
        std::optional<SessionKey>(NfcKey{.reader = "other", .serial = 0})));
}

// Verification 2026-12-02 (plan 0041): the signals reach the owner thread in order, with the
// strings built there (the worker hands plain values over through a BoundedQueue, which TSan can
// follow; a QString built on the worker inside a queued functor was reported as a race).
TEST_F(StickerSessionTest, SignalsArriveInOrderOnTheOwnerThread) {
    auto session = create();
    ASSERT_NE(session, nullptr);
    std::vector<std::string> events;
    int finished = 0;
    QObject::connect(session.get(), &StickerSession::stateChanged, session.get(),
                     [&events](int state) { events.push_back(std::format("state:{}", state)); });
    QObject::connect(session.get(), &StickerSession::basicInfoChanged, session.get(),
                     [&events] { events.emplace_back("basic"); });
    QObject::connect(session.get(), &StickerSession::operationFinished, session.get(),
                     [&events, &finished](const QString& name, bool ok, const QString& errorId) {
                         events.push_back(std::format("finished:{}:{}:{}", name.toStdString(), ok,
                                                      errorId.toStdString()));
                         ++finished;
                     });
    ASSERT_TRUE(session->open().get());
    // Longer than any small-string buffer: the name is a heap allocation of the worker thread.
    const std::string longName = "an-operation-with-a-name-longer-than-sixteen-characters";
    auto failed =
        session->run<int>(longName, [](sticker::StickerClient& /*client*/) -> Result<int> {
            return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "refused"));
        });
    auto basic = session->run<sticker::proto::BasicInfo>(
        "basic-info", [](sticker::StickerClient& client) { return client.basicInfo(); });
    EXPECT_FALSE(failed.get());
    EXPECT_TRUE(basic.get());
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (finished < 3 && std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    ASSERT_EQ(finished, 3);

    const auto at = [&events](const std::string& event) {
        return std::ranges::find(events, event) - events.begin();
    };
    const auto size = static_cast<std::ptrdiff_t>(events.size());
    const std::string ready =
        std::format("state:{}", static_cast<int>(sticker::SessionState::Ready));
    const std::string opened = "finished:open:true:";
    const std::string refused =
        std::format("finished:{}:false:{}", longName, idOf(ErrorCode::UsageInvalidArgument));
    const std::string read = "finished:basic-info:true:";
    ASSERT_LT(at(ready), size);
    ASSERT_LT(at("basic"), size);
    ASSERT_LT(at(opened), size);
    ASSERT_LT(at(refused), size);
    ASSERT_LT(at(read), size);
    EXPECT_LT(at(ready), at(opened));
    EXPECT_LT(at("basic"), at(opened));
    EXPECT_LT(at(opened), at(refused));
    EXPECT_LT(at(refused), at(read));
    session->close();
}

TEST_F(StickerSessionTest, AnotherSerialIsRefused) {
    auto session = create(1234U);
    ASSERT_NE(session, nullptr);
    auto basic = session->open().get();
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::NfcTagLost);
    EXPECT_FALSE(tag()->mbEn()); // plan 0041 addition 2026-11-24: cleared on every exit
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

// Plan 0041 addition 2026-11-24: a close that cancels a running operation (after the 5 s grace)
// still clears MB_EN on the worker, before the link is released (ReaderWorker onExit).
TEST_F(StickerSessionTest, CloseThatCancelsAnOperationClearsMbEn) {
    auto session = create();
    ASSERT_NE(session, nullptr);
    ASSERT_TRUE(session->open().get());
    tag()->busyReplies(1000); // "stream busy" again and again: ~6 s of backoff with MB_EN set
    auto info = session->run<sticker::proto::Info>("info", [](sticker::StickerClient& client) {
        client.setOwnerKey(*crypto::SecretKey::fromHex("000102030405060708090a0b0c0d0e0f"));
        return client.info();
    });
    std::this_thread::sleep_for(200ms);
    EXPECT_TRUE(tag()->mbEn());
    session->close(); // the info job outlives the grace and is cancelled
    const auto cancelled = info.get();
    EXPECT_FALSE(cancelled);
    EXPECT_FALSE(tag()->mbEn());
    EXPECT_EQ(api()->openCards(), 0);
}

// Plan 0041 note 2026-12-01: cancel() returns at once while an operation runs (the GUI thread
// never blocks on hardware); the worker still clears MB_EN, reports Ended, and close() afterwards
// only joins it.
TEST_F(StickerSessionTest, CancelReturnsAtOnceAndStillClearsMbEn) {
    auto session = create();
    ASSERT_NE(session, nullptr);
    ASSERT_TRUE(session->open().get());
    tag()->busyReplies(1000); // "stream busy" again and again: ~6 s of backoff with MB_EN set
    auto info = session->run<sticker::proto::Info>("info", [](sticker::StickerClient& client) {
        client.setOwnerKey(*crypto::SecretKey::fromHex("000102030405060708090a0b0c0d0e0f"));
        return client.info();
    });
    auto queued = session->run<sticker::proto::BasicInfo>(
        "basic", [](sticker::StickerClient& client) { return client.basicInfo(); });
    std::this_thread::sleep_for(200ms);
    EXPECT_TRUE(tag()->mbEn());

    const auto started = std::chrono::steady_clock::now();
    session->cancel();
    EXPECT_LT(std::chrono::steady_clock::now() - started, 100ms);
    session->cancel(); // idempotent

    // The running operation ends with `cancelled` soon (not after the 5 s grace of close()).
    ASSERT_EQ(info.wait_for(2s), std::future_status::ready);
    EXPECT_FALSE(info.get());
    // Completion: state Ended, MB_EN cleared on the worker before the link was released.
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (session->state() != sticker::SessionState::Ended &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }
    EXPECT_EQ(session->state(), sticker::SessionState::Ended);
    EXPECT_FALSE(tag()->mbEn());
    // Nothing new is taken after a cancel.
    auto late = session->run<sticker::proto::BasicInfo>(
        "late", [](sticker::StickerClient& client) { return client.basicInfo(); });
    ASSERT_EQ(late.wait_for(0s), std::future_status::ready);
    EXPECT_FALSE(late.get());

    const auto closing = std::chrono::steady_clock::now();
    session->close(); // only the join of the ended worker
    EXPECT_LT(std::chrono::steady_clock::now() - closing, 1s);
    EXPECT_EQ(registry().stickerSessionCount(), 0U);
    EXPECT_EQ(api()->openCards(), 0);
    // The job that never ran was dropped (its promise goes with the worker's queue).
    session.reset();
    ASSERT_EQ(queued.wait_for(0s), std::future_status::ready);
    EXPECT_THROW({ [[maybe_unused]] const auto dropped = queued.get(); }, std::future_error);
}

// ADR-0412: on an ACR1581 a restart is waited out by asking the user, never with RF off/on.
TEST_F(StickerSessionTest, Acr1581RestartAsksTheUserInsteadOfRfOffOn) {
    constexpr const char* acr1581 =
        "ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader PICC] 00 00";
    auto api = std::make_shared<hw::pcsc::FakePcscApi>();
    api->addReader(acr1581);
    sticker::fake::FakeStickerOptions tagOptions;
    tagOptions.rebootReads = 5;
    auto fakeTag = std::make_shared<sticker::fake::FakeSt25dv>(tagOptions);
    api->setTag(acr1581, fakeTag);
    api->setRfKillsReader(acr1581, true);
    api->setUserReplaces(acr1581, 200ms);
    std::atomic<int> prompts{0};
    auto session = StickerSession::create(
        registry(),
        StickerSession::Options{.api = api,
                                .reader = acr1581,
                                .profile = nullptr,
                                .tagWait = 2s,
                                .expectedSerial = std::nullopt,
                                .onStateChanged = [&prompts](sticker::SessionState state) {
                                    if (state == sticker::SessionState::AwaitingReplace) {
                                        ++prompts;
                                    }
                                }});
    ASSERT_TRUE(session) << session.error().detail;
    ASSERT_TRUE((*session)->open().get());
    auto restart =
        (*session)
            ->run<sticker::RestartResult>("reboot",
                                          [](sticker::StickerClient& client) {
                                              client.setOwnerKey(*crypto::SecretKey::fromHex(
                                                  "000102030405060708090a0b0c0d0e0f"));
                                              return client.reboot();
                                          })
            .get();
    ASSERT_TRUE(restart) << restart.error().detail;
    EXPECT_TRUE(restart->backOnline) << (restart->waitError ? restart->waitError->detail : "");
    EXPECT_EQ(fakeTag->restarts(), 1);
    EXPECT_EQ(api->rfObjectCount(), 0);
    EXPECT_GE(api->userLifts(), 1);
    EXPECT_GE(prompts.load(), 1);
    (*session)->close();
    EXPECT_FALSE(fakeTag->mbEn());
}

} // namespace
} // namespace hwio::device
