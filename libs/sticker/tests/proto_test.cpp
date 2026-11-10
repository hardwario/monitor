// The hand protobuf codec (ADR-0343): Manager docs/mailbox.md §4.4 vectors, the feasibility
// record's real basic_info reply, round trips of every message, unknown-field skipping.

#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/proto/messages.h"
#include "test_util.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace hwio::sticker::proto {
namespace {

using test::hex;
using test::toHex;

TEST(ProtoCodec, MailboxGuideCommandVectors) {
    EXPECT_EQ(toHex(encode(Command{.seq = 1, .body = GetInfo{}})), "08012200");
    EXPECT_EQ(toHex(encode(Command{.seq = 1, .body = SettingsSave{}})), "08013200");
    EXPECT_EQ(toHex(encode(Command{.seq = 2, .body = Reboot{}})), "08023a00");
    EXPECT_EQ(toHex(encode(Command{.seq = 3, .body = ClaimDone{}})), "0803ca0100");
    EXPECT_EQ(toHex(encode(Command{.seq = 1, .body = GetBasicInfo{}})), "0801f20100");
    EXPECT_EQ(toHex(encode(Command{.seq = 2, .body = GetClaimInfo{}})), "0802ea0100");
}

TEST(ProtoCodec, FirmwareVendorResetVector) {
    // tests/nfc_crypto VND_REQ_PLAIN without the version byte: Command{seq=1, vendor_reset{16x AB}}
    const Command command{.seq = 1,
                          .body = VendorReset{.key = std::vector<std::byte>(16, std::byte{0xAB})}};
    EXPECT_EQ(toHex(encode(command)), "0801d201120a10abababababababababababababababab");
}

TEST(ProtoCodec, DecodesTheGuideBasicInfo) {
    auto response = decodeResponse(hex("08 01 52 0e 08 b2 8f 80 87 08 10 29 18 04 20 01 28 05"));
    ASSERT_TRUE(response);
    const auto* basic = std::get_if<BasicInfo>(&response->body);
    ASSERT_NE(basic, nullptr);
    EXPECT_EQ(basic->serialNumber, 2162165682U);
    EXPECT_EQ(basic->nonceCounter, 41U);
    EXPECT_EQ(basic->configVersion, 4U);
    EXPECT_EQ(basic->fwMajor, 1U);
    EXPECT_EQ(basic->fwMinor, 5U);
    EXPECT_EQ(basic->fwPatch, 0U);
}

TEST(ProtoCodec, DecodesTheFeasibilityRecordReply) {
    // plan 0041: STICKER 2162165630 on FW 2.0.0, reply after "03 01".
    auto response = decodeResponse(hex("08 01 52 0C 08 FE 8E 80 87 08 10 06 18 04 20 02"));
    ASSERT_TRUE(response);
    const auto& basic = std::get<BasicInfo>(response->body);
    EXPECT_EQ(basic.serialNumber, 2162165630U);
    EXPECT_EQ(basic.nonceCounter, 6U);
    EXPECT_EQ(basic.configVersion, 4U);
    EXPECT_EQ(basic.fwMajor, 2U);
}

TEST(ProtoCodec, CommandRoundTrips) {
    ConfigValues config;
    config.set(ConfigGroup::Lorawan, 1, std::uint32_t{1});
    config.set(ConfigGroup::Application, 3, std::uint32_t{900});
    config.set(ConfigGroup::Application, 4, true);
    config.set(ConfigGroup::Alarms, 3, hex("0102030405060708090a0b0c0d0e0f101112"));
    const std::vector<Command> commands{
        {.seq = 7, .body = SetParam{.config = config, .save = true, .alarmsReplace = true}},
        {.seq = 8, .body = GetParam{.fields = {{ConfigGroup::Sensors, {11, 12}}}, .page = 1}},
        {.seq = 9, .body = GetConfig{.page = 2}},
        {.seq = 10,
         .body = ResetCounters{.hallLeft = true,
                               .hallRight = std::nullopt,
                               .inputA = false,
                               .inputB = std::nullopt}},
        {.seq = 11, .body = ClockSync{.unixTime = 1700000000}},
        {.seq = 12, .body = ReqHistoryPage{.fromUnix = 1, .toUnix = 2, .startOrd = 3}},
        {.seq = 13, .body = W1ScanCommand{.page = 1}},
        {.seq = 14, .body = SetSecretKey{.key = hex("000102030405060708090a0b0c0d0e0f")}},
        {.seq = 15, .body = ClaimActive{.newClaimToken = hex("a1b2c3d4e5f60718293a4b5c6d7e8f90")}},
        {.seq = 16, .body = BuzzerPlay{.kind = 2, .repeatS = 30}},
        {.seq = 17, .body = GetRadioState{.page = 3}},
        {.seq = 18, .body = Sample{}},
        {.seq = 19, .body = FactoryReset{}},
    };
    for (const Command& command : commands) {
        auto decoded = decodeCommand(encode(command));
        ASSERT_TRUE(decoded) << commandName(command.body);
        EXPECT_EQ(*decoded, command) << commandName(command.body);
    }
}

TEST(ProtoCodec, ResponseRoundTrips) {
    Info info;
    info.fwMajor = 2;
    info.serialNumber = 2162165630;
    info.battery = 3012;
    info.deviceStatus = (1U << 17U);
    info.claimToken = hex("a1b2c3d4e5f60718293a4b5c6d7e8f90");
    info.activeAlarms = {AlarmStatus{.slot = 1, .type = 2, .channel = 0, .sensorType = 2}};
    info.w1SlotState = {1, 0, 2, 0};
    ConfigDump dump;
    dump.config.set(ConfigGroup::Lorawan, 6, hex("0011223344556677"));
    dump.config.set(ConfigGroup::Sensors, 27, std::uint32_t{3});
    Telemetry telemetry;
    telemetry.scalars = {{1, 150}, {3, -1234}, {4, 90}};
    telemetry.w1Sensors = {SensorReading{.slot = 1, .type = 2, .valid = 1, .values = {-560}}};
    RadioState radio;
    radio.fields = {{1, 2}, {5, -97}, {6, -7}, {7, 3600}};
    const std::vector<Response> responses{
        {.seq = 1, .body = Ack{}, .pageIndex = 0, .pageCount = 0},
        {.seq = 2, .body = info, .pageIndex = 1, .pageCount = 2},
        {.seq = 3, .body = dump, .pageIndex = 0, .pageCount = 3},
        {.seq = 4,
         .body = HistoryFrame{.frameIndex = 0,
                              .frameCount = 0,
                              .t0Unix = 100,
                              .samples = hex("0102"),
                              .present = 3,
                              .intervalS = 900,
                              .timeSynced = true,
                              .nextOrd = 42,
                              .hasMore = false,
                              .channels = hex("0001"),
                              .w1Types = {}},
         .pageIndex = 0,
         .pageCount = 0},
        {.seq = 5,
         .body =
             DeviceError{.code = DeviceErrorCode::NotReady, .faultField = 203, .detail = "claimed"},
         .pageIndex = 0,
         .pageCount = 0},
        {.seq = 6,
         .body = W1ScanResult{.roms = {hex("28ff000000000001"), hex("28ff000000000002")}},
         .pageIndex = 0,
         .pageCount = 0},
        {.seq = 7, .body = telemetry, .pageIndex = 0, .pageCount = 0},
        {.seq = 8,
         .body = ClaimInfo{.serialNumber = 5, .claimToken = hex("01")},
         .pageIndex = 0,
         .pageCount = 0},
        {.seq = 9,
         .body = BasicInfo{.serialNumber = 1,
                           .nonceCounter = 2,
                           .configVersion = 4,
                           .fwMajor = 2,
                           .fwMinor = 0,
                           .fwPatch = 0},
         .pageIndex = 0,
         .pageCount = 0},
        {.seq = 10, .body = radio, .pageIndex = 0, .pageCount = 0},
    };
    for (const Response& response : responses) {
        auto decoded = decodeResponse(encode(response));
        ASSERT_TRUE(decoded) << response.seq;
        EXPECT_EQ(*decoded, response) << response.seq;
    }
}

TEST(ProtoCodec, UnknownFieldsAreSkipped) {
    // seq 1, unknown varint field 99, unknown bytes field 98, ack.
    auto response = decodeResponse(hex("0801 98 06 05 92 06 02 aa bb 12 00"));
    ASSERT_TRUE(response);
    EXPECT_TRUE(std::holds_alternative<Ack>(response->body));
    EXPECT_FALSE(decodeResponse(hex("08")));       // truncated varint
    EXPECT_FALSE(decodeResponse(hex("12 05 00"))); // truncated length
}

TEST(ProtoCodec, PagingFallsBackToConfigDumpThenOne) {
    EXPECT_EQ(responsePageCount(Response{.seq = 0, .body = Ack{}, .pageIndex = 0, .pageCount = 4}),
              4U);
    EXPECT_EQ(
        responsePageCount(Response{
            .seq = 0,
            .body = ConfigDump{.pageIndex = 1, .pageCount = 2, .config = {}, .w1SlotType = {}},
            .pageIndex = 0,
            .pageCount = 0}),
        2U);
    EXPECT_EQ(
        responsePageIndex(Response{
            .seq = 0,
            .body = ConfigDump{.pageIndex = 1, .pageCount = 2, .config = {}, .w1SlotType = {}},
            .pageIndex = 0,
            .pageCount = 0}),
        1U);
    EXPECT_EQ(responsePageCount(Response{.seq = 0, .body = Ack{}, .pageIndex = 0, .pageCount = 0}),
              1U);
}

TEST(ProtoCodec, ResponseMustAnswerTheCommand) {
    EXPECT_TRUE(responseAnswersCommand(Info{}, GetInfo{}));
    EXPECT_TRUE(responseAnswersCommand(Ack{}, GetInfo{}));
    EXPECT_TRUE(responseAnswersCommand(DeviceError{}, GetConfig{}));
    EXPECT_FALSE(responseAnswersCommand(ConfigDump{}, GetInfo{}));
    EXPECT_TRUE(responseAnswersCommand(ClaimInfo{}, ClaimActive{}));
    EXPECT_FALSE(responseAnswersCommand(Info{}, Reboot{}));
}

TEST(ConfigSchema, ParsesAndFormatsValues) {
    const Setting* region = findSetting("lorawan.lrw_region");
    ASSERT_NE(region, nullptr);
    EXPECT_EQ(findSetting("lrw_region"), region);
    auto eu = parseSettingValue(*region, "eu868");
    ASSERT_TRUE(eu);
    EXPECT_EQ(std::get<std::uint32_t>(*eu), 0U);
    EXPECT_EQ(formatSettingValue(*region, std::uint32_t{1}), "US915");
    EXPECT_FALSE(parseSettingValue(*region, "mars"));

    const Setting* report = findSetting("application.interval_report");
    ASSERT_NE(report, nullptr);
    EXPECT_TRUE(parseSettingValue(*report, "900"));
    EXPECT_FALSE(parseSettingValue(*report, "59"));
    const Setting* sample = findSetting("interval_sample");
    EXPECT_TRUE(parseSettingValue(*sample, "0")); // zero allowed
    const Setting* deveui = findSetting("lorawan.radio_deveui");
    ASSERT_NE(deveui, nullptr);
    EXPECT_EQ(deveui->protoName, "deveui");
    EXPECT_TRUE(parseSettingValue(*deveui, "00:11:22:33:44:55:66:77"));
    EXPECT_FALSE(parseSettingValue(*deveui, "0011"));
    EXPECT_EQ(findSetting(ConfigGroup::Lorawan, 6), deveui);
    EXPECT_TRUE(findSetting("lrw_nwkkey")->secret);
    EXPECT_FALSE(findSetting("root.secret_key")->onWire);
    EXPECT_EQ(findSetting("nonexistent"), nullptr);
}

} // namespace
} // namespace hwio::sticker::proto
