// St25dvMailbox + MailboxSession + StickerClient on the fake ST25DV, on virtual time (plan 0041
// steps 5-6). The first group ports the 18 behaviour tests of the Manager app
// (test/features/sticker/data/nfc/sticker_mailbox_test.dart); the rest covers the Monitor
// additions (restart window, field loss, set_param splitting, paging, previous key).

#include "fake/fake_st25dv.h"
#include "hwio/core/error.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/clock.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/st25dv_mailbox.h"
#include "hwio/sticker/sticker_client.h"
#include "hwio/sticker/wire_codec.h"
#include "test_util.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::sticker {
namespace {

using namespace std::chrono_literals;
using fake::FakeSt25dv;
using fake::FakeStickerOptions;
using fake::FakeTagLink;

crypto::SecretKey ownerKey() {
    return *crypto::SecretKey::fromHex("000102030405060708090a0b0c0d0e0f");
}
crypto::SecretKey vendorKey() {
    return *crypto::SecretKey::fromHex("101112131415161718191a1b1c1d1e1f");
}
crypto::SecretKey wrongKey() {
    return *crypto::SecretKey::fromHex("ffeeddccbbaa99887766554433221100");
}

template <class Fn> FakeStickerOptions options(Fn&& change) {
    FakeStickerOptions o;
    std::forward<Fn>(change)(o);
    return o;
}

class SessionTest : public ::testing::Test {
protected:
    void make(FakeStickerOptions options = {}) {
        m_tag = std::make_unique<FakeSt25dv>(std::move(options));
        m_link = std::make_unique<FakeTagLink>(*m_tag, m_clock);
        m_session = std::make_unique<MailboxSession>(*m_link, m_clock);
        m_client = std::make_unique<StickerClient>(*m_session);
        m_client->setOwnerKey(ownerKey());
        m_client->setVendorKey(vendorKey());
    }
    void open() {
        auto basic = m_session->open(1s);
        ASSERT_TRUE(basic) << basic.error().detail;
    }
    Result<proto::Response> encrypted(const proto::CommandBody& body,
                                      const crypto::SecretKey& key = ownerKey()) {
        return m_session->encrypted(Channel::Owner, key, body);
    }

    VirtualClock& clock() { return m_clock; }
    FakeSt25dv& tag() { return *m_tag; }
    FakeTagLink& link() { return *m_link; }
    MailboxSession& session() { return *m_session; }
    StickerClient& client() { return *m_client; }

private:
    VirtualClock m_clock;
    std::unique_ptr<FakeSt25dv> m_tag;
    std::unique_ptr<FakeTagLink> m_link;
    std::unique_ptr<MailboxSession> m_session;
    std::unique_ptr<StickerClient> m_client;
};

// ---- Manager behaviour tests --------------------------------------------------------------------

TEST_F(SessionTest, BootstrapWaitsForVccEnablesMbEnReadsBasicInfo) {
    make(options([](FakeStickerOptions& o) { o.vccAfterReads = 5; }));
    auto basic = session().open(1s);
    ASSERT_TRUE(basic) << basic.error().detail;
    EXPECT_EQ(basic->serialNumber, 2162190413U);
    EXPECT_EQ(basic->nonceCounter, 41U);
    EXPECT_TRUE(tag().mbEn());
    EXPECT_EQ(session().state(), SessionState::Ready);
}

TEST_F(SessionTest, NoVccWithinTheWindowIsNoPower) {
    make(options([](FakeStickerOptions& o) { o.vccAfterReads = 1 << 20; }));
    auto basic = session().open(1s);
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::StickerNoPower);
}

TEST_F(SessionTest, MbEnNotStickingIsLegacyFirmware) {
    make(options([](FakeStickerOptions& o) { o.mbEnSticks = false; }));
    auto basic = session().open(1s);
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::StickerLegacyFirmware);
    EXPECT_NE(basic.error().detail.find("MB_MODE 0x00"), std::string::npos);
}

// ADR-0413: MB_EN sticks but nothing answers, and the static GPO lacks RF_PUT_MSG_EN (not what
// firmware 2.0 writes): still legacy, with the registers in the detail.
TEST_F(SessionTest, MbEnWithoutBasicInfoReplyIsLegacyFirmware) {
    make(options([](FakeStickerOptions& o) {
        o.speaksMailbox = false;
        o.gpo = 0xC8;
    }));
    auto basic = session().open(1s);
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::StickerLegacyFirmware);
    EXPECT_NE(basic.error().detail.find("GPO 0xC8"), std::string::npos) << basic.error().detail;
    EXPECT_NE(basic.error().detail.find("MB_MODE 0x01"), std::string::npos);
    EXPECT_FALSE(tag().mbEn()); // cleared on the failed open
}

// Plan 0041 addition 2026-11-24, finding 4 (ADR-0413): a hung firmware 2.0 - VCC_ON 1, MB_EN
// sticks, the request is never read (RF_PUT, then HOST_MISS), GPO 0xD8, MB_MODE 1, and a stale
// hio.stck:inf NDEF record saying 1.4.0 - is "does not answer", not legacy firmware.
TEST_F(SessionTest, HungFirmware2IsNotAnsweringNotLegacy) {
    make(options([](FakeStickerOptions& o) {
        o.readsRequests = false;
        o.ndef = test::hex("e1404001031cd4070f6869"
                           "6f2e7374636b3a696e66312e342e30fe");
    }));
    auto basic = session().open(1s);
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::StickerFirmwareNotAnswering);
    const std::string& detail = basic.error().detail;
    EXPECT_NE(detail.find("EH_CTRL_Dyn 0x0C"), std::string::npos) << detail;
    EXPECT_NE(detail.find("MB_CTRL_Dyn 0x11"), std::string::npos) << detail; // MB_EN, HOST_MISS
    EXPECT_NE(detail.find("GPO 0xD8"), std::string::npos) << detail;
    EXPECT_NE(detail.find("MB_MODE 0x01"), std::string::npos) << detail;
    EXPECT_EQ(tag().userMemoryReads(), 0); // identity never from the NDEF record
    EXPECT_FALSE(tag().mbEn());            // MB_EN cleared on the failed open (finding 3)
    EXPECT_EQ(session().state(), SessionState::Idle);
}

TEST_F(SessionTest, SilentFirmware2RegistersAreNotAnswering) {
    make(options([](FakeStickerOptions& o) { o.speaksMailbox = false; }));
    auto basic = session().open(1s);
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::StickerFirmwareNotAnswering);
}

TEST_F(SessionTest, EncryptedGetInfoSurvivesATagErrorEveryThirdCommand) {
    make(options([](FakeStickerOptions& o) { o.errorEvery = 3; }));
    open();
    for (int i = 0; i < 20; ++i) {
        auto r = encrypted(proto::GetInfo{});
        ASSERT_TRUE(r) << "exchange " << i << ": " << r.error().detail;
        EXPECT_TRUE(std::holds_alternative<proto::Info>(r->body));
    }
    EXPECT_EQ(tag().nonce(), 61U);
    EXPECT_GT(session().stats().value_or(MailboxStats{}).rfRetries, 0);
    EXPECT_LE(tag().maxChunkSeen(), St25dvMailbox::maxReadChunk);
}

TEST_F(SessionTest, PagedGetConfigReadsPageNumbersFromTheResponse) {
    make(options([](FakeStickerOptions& o) { o.configPageFields = 6; }));
    open();
    auto config = client().config();
    ASSERT_TRUE(config) << config.error().detail;
    EXPECT_EQ(config->fieldCount(), tag().persistedConfig().fieldCount());
    EXPECT_EQ(tag().executed().size(), 3U); // 18 fields, 6 per page
}

TEST_F(SessionTest, LostReplyIsServedFromTheRetransmitCache) {
    make();
    open();
    tag().dropReplies(1);
    auto r = encrypted(proto::ResetCounters{});
    ASSERT_TRUE(r) << r.error().detail;
    EXPECT_TRUE(std::holds_alternative<proto::Ack>(r->body));
    EXPECT_EQ(tag().executed(), std::vector<std::string>{"reset_counters"});
}

TEST_F(SessionTest, LostReplyWithoutCacheIsExecutedAndNotRepeated) {
    make(options([](FakeStickerOptions& o) { o.retransmitCache = false; }));
    open();
    tag().dropReplies(1);
    auto r = encrypted(proto::ResetCounters{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, ErrorCode::StickerOutcomeUnknown);
    EXPECT_EQ(tag().executed(), std::vector<std::string>{"reset_counters"});
    // The next command must not reuse the consumed counter.
    auto next = encrypted(proto::GetInfo{});
    ASSERT_TRUE(next) << next.error().detail;
    EXPECT_TRUE(std::holds_alternative<proto::Info>(next->body));
}

TEST_F(SessionTest, AReadWhoseReplyWasLostIsAskedAgainFresh) {
    make(options([](FakeStickerOptions& o) { o.retransmitCache = false; }));
    open();
    tag().dropReplies(1);
    auto r = encrypted(
        proto::ReqHistoryPage{.fromUnix = std::nullopt, .toUnix = std::nullopt, .startOrd = 0});
    ASSERT_TRUE(r) << r.error().detail;
    EXPECT_EQ(tag().executed(), (std::vector<std::string>{"req_history_page", "req_history_page"}));
}

TEST_F(SessionTest, AReadLostEveryTimeGivesUpAfterTheRetries) {
    make(options([](FakeStickerOptions& o) { o.retransmitCache = false; }));
    open();
    tag().dropReplies(99);
    auto r = encrypted(proto::GetInfo{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, ErrorCode::StickerOutcomeUnknown);
    EXPECT_EQ(tag().executed().size(), 1U + MailboxSession::lostReplyRetries);
}

TEST_F(SessionTest, StreamBusyIsWaitedOutAndAskedAgain) {
    make();
    open();
    tag().busyReplies(2);
    const auto before = clock().now();
    auto r = encrypted(proto::GetConfig{});
    ASSERT_TRUE(r) << r.error().detail;
    EXPECT_TRUE(std::holds_alternative<proto::ConfigDump>(r->body));
    EXPECT_EQ(tag().executed().size(), 3U);
    EXPECT_GE(clock().now() - before, 2 * MailboxSession::busyBackoff);
}

TEST_F(SessionTest, StreamBusyPastTheRetriesIsReturnedAsTheAnswer) {
    make();
    open();
    tag().busyReplies(99);
    auto r = encrypted(proto::GetInfo{});
    ASSERT_TRUE(r);
    EXPECT_TRUE(responseIsStreamBusy(*r));
    EXPECT_EQ(tag().executed().size(), 1U + MailboxSession::busyRetries);
}

TEST_F(SessionTest, StreamBusyOnAWriteIsNotRetried) {
    make();
    open();
    tag().busyReplies(1);
    const auto before = clock().now();
    auto r = encrypted(proto::ResetCounters{});
    ASSERT_TRUE(r);
    EXPECT_TRUE(std::holds_alternative<proto::DeviceError>(r->body));
    EXPECT_EQ(tag().executed().size(), 1U);
    EXPECT_LT(clock().now() - before, MailboxSession::busyBackoff);
}

TEST(SessionRules, NotReadyWithAReasonIsFinalNotBusy) {
    const proto::Response claimed{.seq = 1,
                                  .body =
                                      proto::DeviceError{.code = proto::DeviceErrorCode::NotReady,
                                                         .faultField = 0,
                                                         .detail = "claimed"},
                                  .pageIndex = 0,
                                  .pageCount = 0};
    const proto::Response busy{.seq = 1,
                               .body = proto::DeviceError{.code = proto::DeviceErrorCode::NotReady,
                                                          .faultField = 0,
                                                          .detail = ""},
                               .pageIndex = 0,
                               .pageCount = 0};
    EXPECT_FALSE(responseIsStreamBusy(claimed));
    EXPECT_TRUE(responseIsStreamBusy(busy));
    EXPECT_FALSE(responseIsStreamBusy(
        proto::Response{.seq = 1, .body = proto::Ack{}, .pageIndex = 0, .pageCount = 0}));
}

TEST(SessionRules, OnlyReadOnlyCommandsAreRetried) {
    EXPECT_TRUE(commandIsReadOnly(proto::GetInfo{}));
    EXPECT_TRUE(commandIsReadOnly(proto::GetSettings{}));
    EXPECT_FALSE(commandIsReadOnly(proto::SetParam{}));
    EXPECT_FALSE(commandIsReadOnly(proto::Sample{}));
    EXPECT_FALSE(commandIsReadOnly(proto::SettingsSave{}));
    EXPECT_TRUE(commandRestartsDevice(
        proto::SetParam{.config = {}, .save = true, .alarmsReplace = std::nullopt}));
    EXPECT_FALSE(commandRestartsDevice(proto::SetParam{}));
    EXPECT_TRUE(commandRestartsDevice(proto::ClaimActive{}));
}

TEST_F(SessionTest, WrongKeyIsRejectedWithoutALoop) {
    make();
    open();
    auto r = encrypted(proto::GetInfo{}, wrongKey());
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, ErrorCode::StickerRejected);
    EXPECT_EQ(tag().nonce(), 41U);
    EXPECT_LE(tag().rejectedFrames(), 2 * (1 + MailboxSession::lostReplyRetries));
}

TEST_F(SessionTest, RebootTypeAckEndsTheSessionAndTheDeviceComesBack) {
    make();
    open();
    auto r = encrypted(proto::Reboot{});
    ASSERT_TRUE(r) << r.error().detail;
    EXPECT_TRUE(std::holds_alternative<proto::Ack>(r->body));
    EXPECT_TRUE(session().restartPending());
    EXPECT_EQ(session().state(), SessionState::RebootWait);
    auto back = session().awaitRestart();
    ASSERT_TRUE(back) << back.error().detail;
    EXPECT_EQ(tag().restarts(), 1);
    EXPECT_FALSE(session().restartPending());
    EXPECT_GT(link().fieldCycles(), 0);
}

TEST_F(SessionTest, ClaimFlowGetClaimInfoClaimDoneThenClaimed) {
    make();
    open();
    auto info = client().claimInfo();
    ASSERT_TRUE(info) << info.error().detail;
    EXPECT_EQ(test::toHex(info->claimToken), "a1b2c3d4e5f60718293a4b5c6d7e8f90");
    ASSERT_TRUE(client().claimDone());
    auto again = client().claimInfo();
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().code, ErrorCode::StickerDeviceError);
    EXPECT_EQ(again.error().detail, "NOT_READY: claimed");
}

TEST_F(SessionTest, FirmwareClosedTheSessionIsReEnabled) {
    make();
    open();
    tag().setMbEn(false); // e.g. after lrw_join or a pause over 3 s
    auto r = session().plain(proto::GetBasicInfo{});
    ASSERT_TRUE(r) << r.error().detail;
    EXPECT_TRUE(std::holds_alternative<proto::BasicInfo>(r->body));
    EXPECT_EQ(session().stats().value_or(MailboxStats{}).reEnables, 1);
}

// ---- Monitor additions -------------------------------------------------------------------------

TEST_F(SessionTest, StaleHostPutReplyIsDropped) {
    make();
    open();
    tag().dropReplies(0);
    // A reply nobody read (e.g. an earlier exchange timed out on our side).
    ASSERT_TRUE(encrypted(proto::GetInfo{}));
    tag().setMbEn(true);
    auto r = encrypted(proto::GetInfo{});
    ASSERT_TRUE(r);
    EXPECT_GE(session().stats().value_or(MailboxStats{}).exchanges, 2);
}

TEST_F(SessionTest, UnsupportedConfigVersionIsReported) {
    make(options([](FakeStickerOptions& o) { o.configVersion = 5; }));
    auto basic = session().open(1s);
    ASSERT_FALSE(basic);
    EXPECT_EQ(basic.error().code, ErrorCode::StickerUnsupportedConfigVersion);
    EXPECT_FALSE(tag().mbEn()); // MB_EN was set by the bootstrap, cleared on the failed open
}

TEST_F(SessionTest, AFrameLostOnTheLinkIsRecoveredByReacquiring) {
    make();
    open();
    link().loseFrames(St25dvMailbox::rfAttempts); // one whole RF command fails
    auto r = encrypted(proto::GetInfo{});
    ASSERT_TRUE(r) << r.error().detail;
    EXPECT_GE(link().acquisitions(), 2);
}

TEST_F(SessionTest, TagGoneIsTagLost) {
    make();
    open();
    link().setAbsent(true);
    auto r = encrypted(proto::GetInfo{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, ErrorCode::NfcTagLost);
}

TEST_F(SessionTest, ProactiveFieldCycleAfterLongSilence) {
    make();
    open();
    clock().advance(115s);
    ASSERT_TRUE(encrypted(proto::GetInfo{}));
    EXPECT_EQ(link().fieldCycles(), 1);
}

TEST_F(SessionTest, VendorChannelNeverResends) {
    make();
    open();
    tag().dropReplies(1);
    auto r = session().encrypted(Channel::Vendor, vendorKey(), proto::GetInfo{});
    ASSERT_FALSE(r);
    EXPECT_EQ(tag().executed().size(), 1U);
}

TEST_F(SessionTest, SetParamIsSplitAndSavedOnTheLastFrame) {
    make();
    open();
    proto::ConfigValues changes;
    for (std::uint32_t slot = 3; slot <= 18; ++slot) { // 16 alarm rules of 18 B
        changes.set(proto::ConfigGroup::Alarms, slot,
                    test::hex("0102030405060708090a0b0c0d0e0f101112"));
    }
    changes.set(proto::ConfigGroup::Application, 3, std::uint32_t{600});
    const std::vector<proto::SetParam> frames = splitSetParam(changes, true, true);
    ASSERT_GE(frames.size(), 2U);
    EXPECT_TRUE(frames.front().alarmsReplace.value_or(false));
    EXPECT_FALSE(frames.back().alarmsReplace.has_value());
    EXPECT_TRUE(frames.back().save.value_or(false));
    EXPECT_FALSE(frames.front().save.has_value());
    for (const proto::SetParam& frame : frames) {
        EXPECT_LE(proto::encode(proto::Command{.seq = 0xFFFF, .body = frame}).size(),
                  maxRequestPlaintext);
    }
    auto result = client().setParam(changes, true, true);
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(result->frames, static_cast<int>(frames.size()));
    ASSERT_TRUE(result->restart);
    EXPECT_TRUE(result->restart.has_value() && result->restart->backOnline);
    EXPECT_EQ(tag().restarts(), 1);
    const proto::ConfigValues persisted = tag().persistedConfig();
    const proto::FieldValue* report = persisted.find(proto::ConfigGroup::Application, 3);
    ASSERT_NE(report, nullptr);
    EXPECT_EQ(std::get<std::uint32_t>(*report), 600U);
}

TEST_F(SessionTest, SetParamRefusesSettingsNotWritableOverNfc) {
    make();
    open();
    proto::ConfigValues changes;
    changes.set(proto::ConfigGroup::P2p, 1, std::uint32_t{869525000}); // shell only
    auto result = client().setParam(changes, false);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_TRUE(tag().executed().empty());
}

TEST_F(SessionTest, DeviceErrorNamesTheSetting) {
    const Error error = deviceError(proto::DeviceError{
        .code = proto::DeviceErrorCode::NotWritable, .faultField = 108, .detail = ""});
    EXPECT_EQ(error.code, ErrorCode::StickerDeviceError);
    EXPECT_EQ(error.detail, "NOT_WRITABLE (lorawan.lrw_nwkkey)");
}

TEST_F(SessionTest, SetSecretKeyRoundTrip) {
    make();
    open();
    const crypto::SecretKey next = crypto::SecretKey::random();
    auto restart = client().setSecretKey(next);
    ASSERT_TRUE(restart) << restart.error().detail;
    EXPECT_TRUE(restart->backOnline);
    EXPECT_EQ(tag().secretKeyHex(), next.toHexForStorage());
    // The client() now uses the new key.
    auto info = client().info();
    ASSERT_TRUE(info) << info.error().detail;
}

TEST_F(SessionTest, PreviousKeyIsTriedWhenTheCurrentOneIsRejected) {
    make();
    open();
    client().setOwnerKey(wrongKey());
    client().setPreviousOwnerKey(ownerKey());
    auto choice = client().selectOwnerKey();
    ASSERT_TRUE(choice) << choice.error().detail;
    EXPECT_EQ(*choice, OwnerKeyChoice::Previous);
    EXPECT_TRUE(client().info());
}

TEST_F(SessionTest, VendorResetInstallsANewKey) {
    make();
    open();
    const crypto::SecretKey next = crypto::SecretKey::random();
    auto restart = client().vendorReset(next);
    ASSERT_TRUE(restart) << restart.error().detail;
    EXPECT_EQ(tag().secretKeyHex(), next.toHexForStorage());
}

TEST_F(SessionTest, ClaimActiveReturnsTheTokenAndRestarts) {
    make();
    open();
    ASSERT_TRUE(client().claimDone());
    auto result = client().claimActive(test::hex("00112233445566778899aabbccddeeff"));
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(test::toHex(result->claim.claimToken), "00112233445566778899aabbccddeeff");
    EXPECT_TRUE(result->restart.backOnline);
    EXPECT_TRUE(tag().claimActive());
}

TEST_F(SessionTest, HistoryFollowsTheCursor) {
    make(options([](FakeStickerOptions& o) { o.historyRecords = 5; }));
    open();
    int pages = 0;
    auto frames = client().history({}, 400, [&pages](const proto::HistoryFrame&) { ++pages; });
    ASSERT_TRUE(frames) << frames.error().detail;
    EXPECT_EQ(frames->size(), 5U);
    EXPECT_EQ(pages, 5);
    auto capped = client().history({}, 2);
    ASSERT_TRUE(capped);
    EXPECT_EQ(capped->size(), 2U);
}

TEST_F(SessionTest, W1ScanAndSampleAndRadioState) {
    make(options([](FakeStickerOptions& o) {
        o.w1Roms = {test::hex("28ff641e8516036c"), test::hex("28ff641e85160300")};
    }));
    open();
    auto roms = client().w1Scan();
    ASSERT_TRUE(roms);
    EXPECT_EQ(roms->size(), 2U);
    auto telemetry = client().sample();
    ASSERT_TRUE(telemetry);
    EXPECT_EQ(telemetry->scalars.at(3), 2215);
    auto radio = client().radioState();
    ASSERT_TRUE(radio);
    EXPECT_EQ(radio->fields.at(5), -97);
}

TEST_F(SessionTest, FinishClearsMbEn) {
    make();
    open();
    session().finish();
    EXPECT_FALSE(tag().mbEn());
    EXPECT_EQ(session().state(), SessionState::Ended);
}

TEST_F(SessionTest, FinishAfterAFailedCommandClearsMbEn) {
    make();
    open();
    auto r = encrypted(proto::GetInfo{}, wrongKey());
    ASSERT_FALSE(r);
    EXPECT_TRUE(tag().mbEn());
    session().finish();
    EXPECT_FALSE(tag().mbEn());
}

// ---- field recovery per reader (plan 0041 addition 2026-11-24, ADR-0412) ---------------------

class AskUserTest : public SessionTest {
protected:
    void makeAskUser(FakeStickerOptions options = {}) {
        make(std::move(options));
        link().setFieldRecovery(hw::pcsc::FieldRecovery::AskUser);
        session().setStateChangedHandler([this](SessionState state) {
            if (state == SessionState::AwaitingReplace) {
                ++m_prompts;
            }
        });
    }
    [[nodiscard]] int prompts() const { return m_prompts; }

private:
    int m_prompts = 0;
};

TEST_F(AskUserTest, ProactiveCycleAsksTheUserInsteadOfRfOffOn) {
    makeAskUser();
    open();
    clock().advance(115s);
    auto r = encrypted(proto::GetInfo{});
    ASSERT_TRUE(r) << r.error().detail;
    EXPECT_EQ(link().fieldCycles(), 0);
    EXPECT_EQ(link().userLifts(), 1);
    EXPECT_EQ(prompts(), 1);
    EXPECT_EQ(session().state(), SessionState::Ready);
}

TEST_F(AskUserTest, RestartAsksOnceTheDeviceIsPoweredAndComesBack) {
    makeAskUser();
    open();
    auto r = encrypted(proto::Reboot{});
    ASSERT_TRUE(r) << r.error().detail;
    auto back = session().awaitRestart();
    ASSERT_TRUE(back) << back.error().detail;
    EXPECT_EQ(tag().restarts(), 1);
    EXPECT_EQ(link().fieldCycles(), 0);
    EXPECT_EQ(link().userLifts(), 1);
    EXPECT_EQ(prompts(), 1);
}

TEST_F(AskUserTest, NotLiftedWithinTheRebootWindowSaysSo) {
    makeAskUser();
    open();
    link().setUserReplaces(false);
    ASSERT_TRUE(encrypted(proto::Reboot{}));
    auto back = session().awaitRestart();
    ASSERT_FALSE(back);
    EXPECT_EQ(back.error().code, ErrorCode::NfcTagLost);
    EXPECT_NE(back.error().suggestion.find("Lift the STICKER"), std::string::npos)
        << back.error().suggestion;
    EXPECT_EQ(link().fieldCycles(), 0);
    EXPECT_FALSE(session().restartPending());
}

TEST_F(AskUserTest, NoPowerAfterTheRestartIsNoPowerWithoutAPrompt) {
    makeAskUser(options([](FakeStickerOptions& o) { o.rebootReads = 1 << 20; }));
    open();
    ASSERT_TRUE(encrypted(proto::Reboot{}));
    auto back = session().awaitRestart();
    ASSERT_FALSE(back);
    EXPECT_EQ(back.error().code, ErrorCode::StickerNoPower);
    EXPECT_EQ(prompts(), 0);
    EXPECT_EQ(link().userLifts(), 0);
}

TEST_F(AskUserTest, NotLiftedMidSessionClearsMbEnAndSaysSo) {
    makeAskUser();
    open();
    link().setUserReplaces(false);
    clock().advance(115s);
    auto r = encrypted(proto::GetInfo{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, ErrorCode::NfcTagLost);
    EXPECT_EQ(r.error().message, "The STICKER was not lifted and placed back.");
    EXPECT_FALSE(tag().mbEn()); // cleared before the user was asked
    EXPECT_EQ(link().fieldCycles(), 0);
}

// ADR-0412: a recovery after which the reader reports no card suggests re-plugging the reader.
TEST_F(SessionTest, RecoveryThatLosesTheCardSuggestsReplugging) {
    make();
    open();
    clock().advance(115s);
    link().setAbsent(true); // the reader reports no card after the field cycle
    auto r = encrypted(proto::GetInfo{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, ErrorCode::NfcTagLost);
    EXPECT_NE(r.error().suggestion.find("unplug the reader"), std::string::npos)
        << r.error().suggestion;
}

TEST_F(SessionTest, TagMovedAwayWithoutARecoveryKeepsTheUsualSuggestion) {
    make();
    open();
    link().setAbsent(true);
    auto r = encrypted(proto::GetInfo{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, ErrorCode::NfcTagLost);
    EXPECT_EQ(r.error().suggestion.find("unplug the reader"), std::string::npos);
}

// The plan's acr1581_rf_kills case through the real Iso15693Link and the simulated PC/SC service:
// an idle session (proactive cycle, shortened here) and a restart never send RF off/on; the
// simulated user lifts the STICKER each time (ADR-0412).
TEST(AskUserOverPcsc, IdleSessionAndRestartNeverSendRfOffOn) {
    constexpr const char* acr1581 =
        "ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader PICC] 00 00";
    auto api = std::make_shared<hw::pcsc::FakePcscApi>();
    api->addReader(acr1581);
    FakeStickerOptions tagOptions;
    tagOptions.rebootReads = 5;
    auto tag = std::make_shared<FakeSt25dv>(tagOptions);
    api->setTag(acr1581, tag);
    api->setRfKillsReader(acr1581, true);
    api->setUserReplaces(acr1581, 150ms);
    hw::pcsc::ReaderWorker worker(api, acr1581);
    std::promise<std::string> done;
    ASSERT_TRUE(worker.post([&done](hw::pcsc::ReaderWorker::Session& link) {
        SystemClock clock(link.stopToken());
        SessionTimings timings;
        timings.proactiveCycleAfter = 300ms;
        timings.rebootWait = 10s;
        MailboxSession session(link, clock, timings);
        std::string failure;
        if (auto basic = session.open(2s); !basic) {
            failure = "open: " + basic.error().detail;
        } else {
            std::this_thread::sleep_for(400ms); // idle past proactiveCycleAfter
            if (auto r = session.plain(proto::GetBasicInfo{}); !r) {
                failure = "after idle: " + r.error().detail;
            } else if (auto ack = session.encrypted(Channel::Owner, ownerKey(), proto::Reboot{});
                       !ack) {
                failure = "reboot: " + ack.error().detail;
            } else if (auto back = session.awaitRestart(); !back) {
                failure = "restart: " + back.error().detail;
            }
        }
        session.finish();
        done.set_value(failure);
    }));
    EXPECT_EQ(done.get_future().get(), "");
    worker.stop();
    EXPECT_EQ(api->rfObjectCount(), 0);
    EXPECT_GE(api->userLifts(), 2); // the idle cycle and the restart (finish() may add one)
    EXPECT_EQ(tag->restarts(), 1);
    EXPECT_FALSE(tag->mbEn());
}

} // namespace
} // namespace hwio::sticker
