// StickerBatchChange (plan 0068 step A2, ADR-0465) on the simulated PC/SC service with the fake
// STICKER: read first, write only the differing selected settings with save, no restart wait;
// every result kind (unchanged, written, not confirmed, failed: no key, wrong key, rejected value,
// and the open failures), a STICKER placed again, the alarm table replace, the 1-Wire refusal and
// the report CSV.

#include "fake/fake_st25dv.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_batch_change.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"

#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::device {
namespace {

using namespace std::chrono_literals;
using sticker::proto::ConfigGroup;
namespace formats = sticker::formats;

constexpr const char* reader = "ACS ACR1552 1S CL Reader PICC 00 00";
constexpr std::uint32_t serial = 2162190413;

const sticker::Setting& setting(const char* key) {
    static const sticker::Setting none{};
    const sticker::Setting* found = sticker::findSetting(key);
    EXPECT_NE(found, nullptr) << key;
    return found != nullptr ? *found : none;
}

// The error code of a result (internal.unexpected when there is none).
ErrorCode codeOf(const StickerBatchResult& result) {
    return result.error.transform([](const Error& e) { return e.code; })
        .value_or(ErrorCode::InternalUnexpected);
}

// interval_report = `seconds`.
StickerBatchSelection reportEvery(std::uint32_t seconds) {
    StickerBatchSelection selection;
    const sticker::Setting& report = setting("application.interval_report");
    selection.settings.set(report.group.value_or(ConfigGroup{}), report.field, seconds);
    return selection;
}

sticker::proto::Bytes rule(std::uint8_t slot, float lo, float hi) {
    formats::AlarmRule r;
    r.slot = slot;
    r.channel = 0;
    r.sensorType = slot == 0 ? formats::sensorTypeMotherboard : std::uint8_t{3};
    r.lo = lo;
    r.hi = hi;
    return formats::encodeAlarmRule(r);
}

int count(const std::vector<std::string>& executed, const std::string& command) {
    return static_cast<int>(std::ranges::count(executed, command));
}

class StickerBatchChangeTest : public ::testing::Test {
protected:
    void SetUp() override {
        RegistryOptions options;
        const std::filesystem::path root(m_dir.path().toStdString());
        options.instanceRoot = root / "jlink";
        options.lockDirectory = root / "locks";
        options.consoleDirectory = root / "console";
        m_registry = std::make_unique<SessionRegistry>(options);
        m_api = std::make_shared<hw::pcsc::FakePcscApi>();
        m_api->addReader(reader);
        place();
        auto keys = sticker::KeyStore::parse("serial,name,secret_key\n2162190413,Front door,"
                                             "000102030405060708090a0b0c0d0e0f\n");
        ASSERT_TRUE(keys);
        m_keys = std::make_unique<sticker::KeyStore>(std::move(*keys));
    }

    // A new fake STICKER on the reader.
    void place(const std::function<void(sticker::fake::FakeStickerOptions&)>& tweak = {}) {
        sticker::fake::FakeStickerOptions options;
        options.rebootReads = 3;
        if (tweak) {
            tweak(options);
        }
        m_tag = std::make_shared<sticker::fake::FakeSt25dv>(options);
        m_api->setTag(reader, m_tag);
    }

    std::unique_ptr<StickerSession> open(Result<sticker::proto::BasicInfo>& basic) {
        auto session =
            StickerSession::create(*m_registry, StickerSession::Options{.api = m_api,
                                                                        .reader = reader,
                                                                        .profile = nullptr,
                                                                        .tagWait = 2s,
                                                                        .expectedSerial = {},
                                                                        .onStateChanged = {}});
        EXPECT_TRUE(session);
        if (!session) {
            return nullptr;
        }
        basic = (*session)->open().get();
        return std::move(*session);
    }

    // Opens a session on the STICKER on the reader and runs the batch change on it; closes it.
    StickerBatchResult run(const StickerBatchSelection& selection,
                           sticker::IKeyProvider* keys = nullptr) {
        auto engine = StickerBatchChange::create(
            StickerBatchChange::Options{.selection = selection,
                                        .keys = keys != nullptr ? keys : m_keys.get(),
                                        .recorder = nullptr});
        EXPECT_TRUE(engine) << (engine ? "" : engine.error().detail);
        if (!engine) {
            return {};
        }
        Result<sticker::proto::BasicInfo> basic = std::unexpected(Error{});
        auto session = open(basic);
        if (!session || !basic) {
            ADD_FAILURE() << "not opened: " << (basic ? "" : basic.error().detail);
            return {};
        }
        Result<StickerBatchResult> result = engine->change(*session, *basic).get();
        session->close();
        EXPECT_TRUE(result);
        return result ? std::move(*result) : StickerBatchResult{};
    }

    sticker::fake::FakeSt25dv& tag() { return *m_tag; }
    sticker::KeyStore& keys() { return *m_keys; }

private:
    QTemporaryDir m_dir;
    std::unique_ptr<SessionRegistry> m_registry;
    std::shared_ptr<hw::pcsc::FakePcscApi> m_api;
    std::shared_ptr<sticker::fake::FakeSt25dv> m_tag;
    std::unique_ptr<sticker::KeyStore> m_keys;
};

TEST_F(StickerBatchChangeTest, AStickerThatAlreadyHasTheSettingsIsNotWritten) {
    const StickerBatchResult result = run(reportEvery(900)); // the fake's value
    EXPECT_EQ(result.outcome, StickerBatchOutcome::Unchanged);
    EXPECT_EQ(result.serial, serial);
    EXPECT_EQ(result.name, "Front door");
    EXPECT_EQ(result.firmware, "2.0.0");
    EXPECT_TRUE(result.changed.empty());
    EXPECT_FALSE(result.error);
    EXPECT_EQ(count(tag().executed(), "set_param"), 0);
    EXPECT_EQ(tag().restarts(), 0);
    EXPECT_FALSE(tag().mbEn());
}

TEST_F(StickerBatchChangeTest, OnlyTheDifferingSettingsAreWrittenWithSaveAndNoRestartWait) {
    StickerBatchSelection selection = reportEvery(600);
    const sticker::Setting& sample = setting("application.interval_sample");
    selection.settings.set(sample.group.value_or(ConfigGroup{}), sample.field,
                           std::uint32_t{60}); // as the device has
    const StickerBatchResult result = run(selection);
    ASSERT_EQ(result.outcome, StickerBatchOutcome::Written)
        << (result.error ? result.error->detail : "");
    EXPECT_EQ(result.changed, std::vector<std::string>{"application.interval_report"});
    EXPECT_EQ(count(tag().executed(), "set_param"), 1);
    const sticker::Setting& report = setting("application.interval_report");
    const sticker::proto::ConfigValues saved = tag().persistedConfig();
    const auto* persisted = saved.find(report.group.value_or(ConfigGroup{}), report.field);
    ASSERT_NE(persisted, nullptr);
    EXPECT_EQ(*persisted, sticker::proto::FieldValue{std::uint32_t{600}});
    // Not waited for: no get_basic_info / config read after the write.
    EXPECT_EQ(tag().executed().back(), "set_param");

    // Placed again: read, already set, nothing written.
    const StickerBatchResult again = run(selection);
    EXPECT_EQ(again.outcome, StickerBatchOutcome::Unchanged);
    EXPECT_EQ(count(tag().executed(), "set_param"), 1);
}

TEST_F(StickerBatchChangeTest, TheAlarmTableIsReplacedAsAWholeWhenAnyRuleDiffers) {
    StickerBatchSelection selection;
    selection.replaceAlarms = true;
    selection.alarmRules.set(ConfigGroup::Alarms, formats::alarmRuleField(0), rule(0, 10, 30));
    selection.alarmRules.set(ConfigGroup::Alarms, formats::alarmRuleField(1), rule(0, -5, 5));
    const StickerBatchResult result = run(selection);
    ASSERT_EQ(result.outcome, StickerBatchOutcome::Written)
        << (result.error ? result.error->detail : "");
    EXPECT_EQ(result.changed, std::vector<std::string>{"alarms"});
    const auto persisted = tag().persistedConfig();
    for (std::uint32_t i = 0; i < formats::alarmRuleCount; ++i) {
        const auto* got = persisted.find(ConfigGroup::Alarms, formats::alarmRuleField(i));
        const auto* want =
            selection.alarmRules.find(ConfigGroup::Alarms, formats::alarmRuleField(i));
        const auto decode = [](const sticker::proto::FieldValue* v) {
            const auto* b = v != nullptr ? std::get_if<sticker::proto::Bytes>(v) : nullptr;
            return b != nullptr ? formats::decodeAlarmRule(*b) : std::nullopt;
        };
        EXPECT_EQ(decode(got), decode(want)) << "rule " << i;
    }
    // The same table again: unchanged.
    EXPECT_EQ(run(selection).outcome, StickerBatchOutcome::Unchanged);

    // An empty table clears every rule.
    StickerBatchSelection none;
    none.replaceAlarms = true;
    const StickerBatchResult cleared = run(none);
    EXPECT_EQ(cleared.outcome, StickerBatchOutcome::Written);
    const sticker::proto::ConfigValues saved = tag().persistedConfig();
    const auto* first = saved.find(ConfigGroup::Alarms, formats::alarmRuleField(0));
    const auto* bytes = first != nullptr ? std::get_if<sticker::proto::Bytes>(first) : nullptr;
    EXPECT_FALSE(bytes != nullptr && formats::decodeAlarmRule(*bytes));
}

TEST_F(StickerBatchChangeTest, ARejectedValueFailsTheRowWithTheDeviceError) {
    place([](sticker::fake::FakeStickerOptions& o) { o.rejectUntypedW1Targets = true; });
    StickerBatchSelection selection;
    selection.replaceAlarms = true;
    selection.alarmRules.set(ConfigGroup::Alarms, formats::alarmRuleField(0), rule(1, 0, 10));
    const StickerBatchResult result = run(selection);
    EXPECT_EQ(result.outcome, StickerBatchOutcome::Failed);
    ASSERT_TRUE(result.error);
    EXPECT_EQ(codeOf(result), ErrorCode::StickerDeviceError);
    EXPECT_EQ(result.changed, std::vector<std::string>{"alarms"});
    EXPECT_EQ(tag().restarts(), 0);
}

TEST_F(StickerBatchChangeTest, ALostReplyToTheWriteIsNotConfirmed) {
    place([](sticker::fake::FakeStickerOptions& o) { o.retransmitCache = false; });
    tag().dropRepliesOf("set_param", 1);
    const StickerBatchResult result = run(reportEvery(300));
    EXPECT_EQ(result.outcome, StickerBatchOutcome::NotConfirmed);
    ASSERT_TRUE(result.error);
    EXPECT_EQ(codeOf(result), ErrorCode::StickerOutcomeUnknown);
    EXPECT_EQ(count(tag().executed(), "set_param"), 1);
}

TEST_F(StickerBatchChangeTest, NoKeyAndAWrongKeyFailWithoutWriting) {
    auto none = sticker::KeyStore::parse("serial,name,secret_key\n1,Other,"
                                         "000102030405060708090a0b0c0d0e0f\n");
    ASSERT_TRUE(none);
    const StickerBatchResult unknown = run(reportEvery(600), &*none);
    EXPECT_EQ(unknown.outcome, StickerBatchOutcome::Failed);
    ASSERT_TRUE(unknown.error);
    EXPECT_EQ(codeOf(unknown), ErrorCode::StickerUnknownDevice);
    EXPECT_EQ(unknown.serial, serial);
    EXPECT_TRUE(tag().executed().empty());

    auto wrong = sticker::KeyStore::parse("serial,name,secret_key\n2162190413,Front door,"
                                          "ffeeddccbbaa99887766554433221100\n");
    ASSERT_TRUE(wrong);
    const StickerBatchResult rejected = run(reportEvery(600), &*wrong);
    EXPECT_EQ(rejected.outcome, StickerBatchOutcome::Failed);
    ASSERT_TRUE(rejected.error);
    EXPECT_EQ(codeOf(rejected), ErrorCode::StickerRejected);
    EXPECT_EQ(count(tag().executed(), "set_param"), 0);
}

TEST_F(StickerBatchChangeTest, OpenFailuresAreDeviceResultsAndReaderErrorsStopTheRun) {
    struct Case {
        std::function<void(sticker::fake::FakeStickerOptions&)> tweak;
        ErrorCode code;
    };
    const std::vector<Case> cases{
        {[](sticker::fake::FakeStickerOptions& o) { o.mbEnSticks = false; },
         ErrorCode::StickerLegacyFirmware},
        {[](sticker::fake::FakeStickerOptions& o) { o.speaksMailbox = false; },
         ErrorCode::StickerFirmwareNotAnswering},
        {[](sticker::fake::FakeStickerOptions& o) { o.configVersion = 99; },
         ErrorCode::StickerUnsupportedConfigVersion},
        {[](sticker::fake::FakeStickerOptions& o) { o.vccAfterReads = 100000; },
         ErrorCode::StickerNoPower},
    };
    for (const Case& c : cases) {
        place(c.tweak);
        Result<sticker::proto::BasicInfo> basic = std::unexpected(Error{});
        auto session = open(basic);
        ASSERT_NE(session, nullptr);
        ASSERT_FALSE(basic);
        EXPECT_EQ(basic.error().code, c.code) << basic.error().detail;
        EXPECT_EQ(classifyBatchOpenError(basic.error().code), BatchOpenError::Device);
        const StickerBatchResult row = StickerBatchChange::failed(basic.error());
        EXPECT_EQ(row.outcome, StickerBatchOutcome::Failed);
        EXPECT_FALSE(row.serial);
        EXPECT_FALSE(tag().mbEn());
        session->close();
    }
    EXPECT_EQ(classifyBatchOpenError(ErrorCode::StickerUnknownDevice), BatchOpenError::Device);
    EXPECT_EQ(classifyBatchOpenError(ErrorCode::StickerRejected), BatchOpenError::Device);
    EXPECT_EQ(classifyBatchOpenError(ErrorCode::NfcNoTag), BatchOpenError::Wait);
    EXPECT_EQ(classifyBatchOpenError(ErrorCode::NfcTagLost), BatchOpenError::Wait);
    EXPECT_EQ(classifyBatchOpenError(ErrorCode::NfcNoReader), BatchOpenError::Reader);
    EXPECT_EQ(classifyBatchOpenError(ErrorCode::DependencyPcscNotFound), BatchOpenError::Reader);
    EXPECT_EQ(classifyBatchOpenError(ErrorCode::NfcReaderFailed), BatchOpenError::Reader);
}

TEST_F(StickerBatchChangeTest, OneWireSettingsCannotBeSelected) {
    StickerBatchSelection selection = reportEvery(600);
    const sticker::Setting& rom = setting("sensors.sensor1_rom");
    EXPECT_FALSE(batchSelectable(rom));
    EXPECT_FALSE(batchSelectable(setting("sensors.sensor2_type")));
    EXPECT_TRUE(batchSelectable(setting("application.interval_report")));
    selection.settings.set(rom.group.value_or(ConfigGroup{}), rom.field,
                           sticker::proto::Bytes(rom.size, std::byte{0x28}));
    auto refused = StickerBatchChange::create(
        StickerBatchChange::Options{.selection = selection, .keys = &keys(), .recorder = nullptr});
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_FALSE(StickerBatchChange::create(
        StickerBatchChange::Options{.selection = {}, .keys = &keys(), .recorder = nullptr}));

    // From a template / file: the 1-Wire settings are left out and named.
    sticker::proto::ConfigValues config = selection.settings;
    config.set(ConfigGroup::Alarms, formats::alarmRuleField(2), rule(0, 1, 2));
    const BatchSelectionFromConfig from = batchSelectionFrom(config);
    EXPECT_EQ(from.dropped, std::vector<std::string>{"sensors.sensor1_rom"});
    EXPECT_TRUE(from.selection.replaceAlarms);
    EXPECT_EQ(from.selection.count(), 2U);
    EXPECT_TRUE(validateBatchSelection(from.selection));
}

// ADR-0469: DevEUI, JoinEUI, DevAddr and the four LoRaWAN keys belong to one STICKER: the engine
// refuses a selection with any of them; a template / file leaves them out and names them.
TEST_F(StickerBatchChangeTest, PerDeviceSettingsAreRefusedAndLeftOutOfATemplate) {
    const std::vector<const char*> perDevice{
        "lorawan.radio_deveui", "lorawan.lrw_joineui",  "lorawan.lrw_devaddr",
        "lorawan.lrw_nwkkey",   "lorawan.radio_appkey", "lorawan.lrw_nwkskey",
        "lorawan.lrw_appskey"};
    std::size_t counted = 0;
    for (const sticker::Setting& s : sticker::settings()) {
        counted += sticker::isPerDeviceSetting(s) ? 1U : 0U;
    }
    EXPECT_EQ(counted, perDevice.size());
    sticker::proto::ConfigValues config = reportEvery(600).settings;
    for (const char* key : perDevice) {
        const sticker::Setting& s = setting(key);
        EXPECT_TRUE(sticker::isPerDeviceSetting(s)) << key;
        EXPECT_FALSE(batchSelectable(s)) << key;
        StickerBatchSelection selection = reportEvery(600);
        const sticker::proto::FieldValue value = sticker::proto::Bytes(s.size, std::byte{0x11});
        selection.settings.set(s.group.value_or(ConfigGroup{}), s.field, value);
        config.set(s.group.value_or(ConfigGroup{}), s.field, value);
        auto refused = StickerBatchChange::create(StickerBatchChange::Options{
            .selection = selection, .keys = &keys(), .recorder = nullptr});
        ASSERT_FALSE(refused) << key;
        EXPECT_EQ(refused.error().code, ErrorCode::UsageInvalidArgument) << key;
        EXPECT_NE(refused.error().detail.find("belongs to one STICKER"), std::string::npos)
            << refused.error().detail;
    }
    EXPECT_FALSE(sticker::isPerDeviceSetting(setting("lorawan.lrw_region")));
    EXPECT_TRUE(batchSelectable(setting("lorawan.lrw_region")));

    const BatchSelectionFromConfig from = batchSelectionFrom(config);
    EXPECT_EQ(from.perDevice.size(), perDevice.size());
    EXPECT_EQ(from.dropped, from.perDevice);
    EXPECT_EQ(from.selection.count(), 1U); // only interval_report is taken over
    EXPECT_TRUE(validateBatchSelection(from.selection));
}

TEST_F(StickerBatchChangeTest, TheReportHasNoKeysAndNoValues) {
    const StickerBatchResult written = run(reportEvery(600));
    StickerBatchResult failed =
        StickerBatchChange::failed(makeError(ErrorCode::StickerLegacyFirmware, "registers"));
    failed.at = written.at;
    const std::vector<StickerBatchResult> rows{written, failed};
    const std::string csv = buildBatchReportCsv(rows);
    EXPECT_TRUE(csv.starts_with("serial,name,result,changed_settings,error,time\r\n")) << csv;
    EXPECT_NE(csv.find("2162190413,Front door,written,application.interval_report,,"),
              std::string::npos)
        << csv;
    EXPECT_NE(csv.find(",,failed,,sticker.legacy_firmware,"), std::string::npos) << csv;
    EXPECT_EQ(csv.find("000102030405060708090a0b0c0d0e0f"), std::string::npos);
    EXPECT_EQ(csv.find("600"), std::string::npos);
}

// Plan 0068 phase C: what the database records of a result.
TEST_F(StickerBatchChangeTest, ResultRecordsCarryTheIdAndTheWrittenSettings) {
    const StickerBatchSelection selection = reportEvery(600);
    StickerBatchResult written;
    written.serial = 7;
    written.outcome = StickerBatchOutcome::Written;
    written.changed = {"application.interval_report"};
    const BatchResultRecord record =
        batchResultRecord(written, selection).value_or(BatchResultRecord{});
    EXPECT_EQ(record.serial, 7U);
    EXPECT_EQ(record.resultId, "written");
    EXPECT_EQ(record.written.value_or(sticker::proto::ConfigValues{}), selection.settings);
    EXPECT_FALSE(selection.settings.empty());

    StickerBatchResult unchanged = written;
    unchanged.outcome = StickerBatchOutcome::Unchanged;
    const BatchResultRecord same =
        batchResultRecord(unchanged, selection).value_or(BatchResultRecord{});
    EXPECT_EQ(same.resultId, "unchanged");
    EXPECT_FALSE(same.written);

    const StickerBatchResult failed = StickerBatchChange::failed(
        makeError(ErrorCode::StickerUnknownDevice, "no key"), std::uint32_t{8});
    const BatchResultRecord failure =
        batchResultRecord(failed, selection).value_or(BatchResultRecord{});
    EXPECT_EQ(failure.resultId, "sticker.unknown_device");
    EXPECT_FALSE(failure.written);

    // No serial: nothing to record.
    EXPECT_FALSE(batchResultRecord(
        StickerBatchChange::failed(makeError(ErrorCode::StickerLegacyFirmware, "registers")),
        selection));
}

} // namespace
} // namespace hwio::device
