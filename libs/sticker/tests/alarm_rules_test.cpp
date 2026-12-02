// Alarm rules, rule targets and the history coverage estimate (plan 0042 step 5): vectors of the
// Manager's alarm_rule_v2_test.dart, alarm_targets_test.dart and history_coverage_test.dart.

#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/wire.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

namespace hwio::sticker::formats {
namespace {

proto::Bytes hex(std::string_view text) {
    proto::Bytes out;
    int high = -1;
    for (const char c : text) {
        int value = -1;
        if (c >= '0' && c <= '9') {
            value = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            value = c - 'a' + 10;
        }
        if (value < 0) {
            continue;
        }
        if (high < 0) {
            high = value;
        } else {
            out.push_back(static_cast<std::byte>((high << 4) | value));
            high = -1;
        }
    }
    return out;
}

TEST(AlarmRules, EncodesTheFirmwareBytes) {
    const AlarmRule disabledRate{.slot = 0,
                                 .channel = 6,
                                 .sensorType = 1,
                                 .enabled = false,
                                 .fromState = 0,
                                 .toState = 0,
                                 .lo = 99,
                                 .hi = 5,
                                 .dwell = 10};
    const proto::Bytes disabledRateBytes = hex("01 00 06 01 00 00 0000c642 0000a040 00002041");
    EXPECT_EQ(encodeAlarmRule(disabledRate), disabledRateBytes);
    EXPECT_EQ(decodeAlarmRule(disabledRateBytes), disabledRate);

    const AlarmRule dallasNegative{.slot = 4,
                                   .channel = 0,
                                   .sensorType = 2,
                                   .enabled = true,
                                   .fromState = 0,
                                   .toState = 0,
                                   .lo = -20.5F,
                                   .hi = 0,
                                   .dwell = 0};
    const proto::Bytes dallasBytes = hex("03 04 00 02 00 00 0000a4c1 00000000 00000000");
    EXPECT_EQ(encodeAlarmRule(dallasNegative), dallasBytes);
    EXPECT_EQ(decodeAlarmRule(dallasBytes), dallasNegative);
}

TEST(AlarmRules, EmptyAndForeignBlobsAreNoRule) {
    EXPECT_EQ(emptyAlarmRule().size(), alarmRuleSize);
    EXPECT_FALSE(decodeAlarmRule(emptyAlarmRule()));
    proto::Bytes enabledOnly = emptyAlarmRule();
    enabledOnly[0] = std::byte{0x02};
    EXPECT_FALSE(decodeAlarmRule(enabledOnly));                       // enabled without present
    EXPECT_FALSE(decodeAlarmRule(proto::Bytes(17, std::byte{0x03}))); // a firmware 1.4 rule
    EXPECT_FALSE(decodeAlarmRule(proto::Bytes(19, std::byte{0x03})));
    proto::Bytes unknownFlags = emptyAlarmRule();
    unknownFlags[0] = std::byte{0xFD}; // bit 1 clear
    const auto rule = decodeAlarmRule(unknownFlags);
    ASSERT_TRUE(rule);
    EXPECT_FALSE(rule.value_or(AlarmRule{}).enabled);
    EXPECT_EQ(encodeAlarmRule(rule.value_or(AlarmRule{}))[0], std::byte{0x01});
}

TEST(AlarmRules, FieldNumbers) {
    EXPECT_EQ(alarmRuleField(0), 3U);
    EXPECT_EQ(alarmRuleField(15), 18U);
    EXPECT_EQ(alarmRuleIndex(3), 0U);
    EXPECT_EQ(alarmRuleIndex(18), 15U);
    EXPECT_FALSE(alarmRuleIndex(2));
    EXPECT_FALSE(alarmRuleIndex(19));
}

TEST(AlarmRules, ShapeChecks) {
    AlarmRule rule{.slot = 0,
                   .channel = 0,
                   .sensorType = 1,
                   .enabled = true,
                   .fromState = 0,
                   .toState = 1,
                   .lo = 10,
                   .hi = 30,
                   .dwell = 0};
    EXPECT_TRUE(alarmRuleShapeValid(rule, ChannelKind::Threshold));
    rule.dwell = 3600;
    EXPECT_TRUE(alarmRuleShapeValid(rule, ChannelKind::Threshold));
    rule.dwell = 3600.01F;
    EXPECT_FALSE(alarmRuleShapeValid(rule, ChannelKind::Threshold));
    rule.dwell = -1;
    EXPECT_FALSE(alarmRuleShapeValid(rule, ChannelKind::Rate));
    rule.dwell = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(alarmRuleShapeValid(rule, ChannelKind::State));
    rule.dwell = 0;
    rule.hi = 10; // not above lo
    EXPECT_FALSE(alarmRuleShapeValid(rule, ChannelKind::Threshold));
    EXPECT_TRUE(alarmRuleShapeValid(rule, ChannelKind::Rate));
    rule.hi = -1;
    EXPECT_FALSE(alarmRuleShapeValid(rule, ChannelKind::Rate));
    rule.toState = 2;
    EXPECT_FALSE(alarmRuleShapeValid(rule, ChannelKind::State));
    EXPECT_FALSE(alarmRuleShapeValid(rule, ChannelKind::None));
}

TEST(AlarmRules, DuplicatesIgnoreTheEnabledFlag) {
    const AlarmRule on{.slot = 1,
                       .channel = 1,
                       .sensorType = 3,
                       .enabled = true,
                       .fromState = 0,
                       .toState = 1,
                       .lo = 1,
                       .hi = 2,
                       .dwell = 3};
    AlarmRule off = on;
    off.enabled = false;
    EXPECT_TRUE(alarmRulesDuplicate(on, off));
    EXPECT_NE(on, off);
    AlarmRule other = on;
    other.slot = 2;
    EXPECT_FALSE(alarmRulesDuplicate(on, other));
}

TEST(AlarmRules, TargetsFollowTheSlotTypes) {
    const SlotTypes slotTypes{2, 0, 3, 0}; // s1 dallas, s3 machine probe
    EXPECT_EQ(alarmSlots(slotTypes), (std::vector<std::uint32_t>{0, 1, 3}));
    EXPECT_EQ(alarmSlotType(0, slotTypes), sensorTypeMotherboard);
    EXPECT_EQ(alarmSlotType(3, slotTypes), 3U);
    EXPECT_EQ(alarmSlotType(5, slotTypes), sensorTypeNone);

    // Motherboard: no orientation, altitude (kind none) or battery (watchdog).
    const auto motherboard = alarmTargets(0, slotTypes);
    EXPECT_EQ(motherboard.size(), 19U);
    for (const SensorChannelInfo* channel : motherboard) {
        EXPECT_NE(channel->name, "accel-orientation");
        EXPECT_NE(channel->name, "altitude");
        EXPECT_NE(channel->name, "battery-voltage");
    }
    ASSERT_EQ(alarmTargets(1, slotTypes).size(), 1U);
    EXPECT_EQ(alarmTargets(3, slotTypes).size(), 9U);
    EXPECT_TRUE(alarmTargets(2, slotTypes).empty());
    // A motherboard type in a 1-Wire slot does not fit.
    EXPECT_TRUE(alarmTargets(1, SlotTypes{1, 0, 0, 0}).empty());

    const AlarmRule rule{.slot = 1,
                         .channel = 0,
                         .sensorType = 2,
                         .enabled = true,
                         .fromState = 0,
                         .toState = 1,
                         .lo = 0,
                         .hi = 1,
                         .dwell = 0};
    EXPECT_FALSE(alarmRuleStale(rule, slotTypes));
    EXPECT_TRUE(alarmRuleStale(rule, SlotTypes{3, 0, 0, 0}));
}

TEST(HistoryCoverage, RecordBytes) {
    const SlotTypes none{0, 0, 0, 0};
    EXPECT_EQ(historyRecordBytes({}, none), 0U);
    EXPECT_EQ(historyRecordBytes(hex("00"), none), 2U);
    EXPECT_EQ(historyRecordBytes(hex("01"), none), 1U);
    EXPECT_EQ(historyRecordBytes(hex("00 01 ff ff"), none), 3U);
    EXPECT_EQ(historyRecordBytes(hex("06"), none), 4U);
    EXPECT_EQ(historyRecordBytes(hex("00 20"), SlotTypes{2, 0, 0, 0}), 4U);
    EXPECT_FALSE(historyRecordBytes(hex("20"), none)); // slot 1 untyped
    EXPECT_FALSE(historyRecordBytes(hex("16"), none)); // motherboard channel 22
}

TEST(HistoryCoverage, CapacityAndSpan) {
    EXPECT_EQ(historyCapacityRecords(1), 28112U);
    EXPECT_EQ(historyCapacityRecords(2), 14048U);
    EXPECT_EQ(historyCapacityRecords(3), 9360U);
    EXPECT_EQ(historyCapacityRecords(96), 288U);
    EXPECT_EQ(historyCapacityRecords(0), 0U);
    EXPECT_EQ(historyCapacityRecords(2000), 0U);

    const auto coverage = historyCoverage(3, 900);
    ASSERT_TRUE(coverage);
    EXPECT_EQ(coverage.value_or(HistoryCoverage{}).records, 9360U);
    EXPECT_EQ(coverage.value_or(HistoryCoverage{}).spanSeconds(),
              std::uint64_t{(97 * 24) + 12} * 3600);
    EXPECT_TRUE(historyCoverage(2, 60));
    EXPECT_EQ(historyCoverage(1, 86400).value_or(HistoryCoverage{}).spanSeconds(),
              std::uint64_t{28112} * 86400);
    EXPECT_FALSE(historyCoverage(2, 59));
    EXPECT_FALSE(historyCoverage(2, 86401));
    EXPECT_FALSE(historyCoverage(0, 900));
}

TEST(HistoryCoverage, SpanLabel) {
    constexpr std::uint64_t day = 86400;
    EXPECT_EQ(historySpanLabel(5400), (HistorySpanLabel{HistorySpanUnit::Hours, 2})); // 1.5 h
    EXPECT_EQ(historySpanLabel(2 * day), (HistorySpanLabel{HistorySpanUnit::Days, 2}));
    EXPECT_EQ(historySpanLabel(20 * day), (HistorySpanLabel{HistorySpanUnit::Days, 20}));
    EXPECT_EQ(historySpanLabel(21 * day), (HistorySpanLabel{HistorySpanUnit::Weeks, 3}));
    EXPECT_EQ(historySpanLabel((97 * day) + (day / 2)),
              (HistorySpanLabel{HistorySpanUnit::Months, 3}));
    EXPECT_EQ(historySpanLabel(730 * day), (HistorySpanLabel{HistorySpanUnit::Years, 2}));
}

} // namespace
} // namespace hwio::sticker::formats
