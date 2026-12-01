#pragma once

// STICKER firmware v2.0.0 alarm rules and the history coverage estimate (plan 0042 step 5: the
// Configuration page's Alarms and History sections and the alarm wizard). Ports of the Manager's
// alarm_rule_v2.dart, alarm_targets.dart (rule targets) and history_coverage.dart; pure functions,
// UI-independent.
//
// A rule is one of the 16 settings alarms.alarm_0..alarm_15 (proto fields 3..18), an 18-byte
// little-endian blob (firmware app_alarm_rules.c pack_rule / unpack_rule, the comment above
// alarm_0 in app_config.yml):
//   [0] flags bit0 = present, bit1 = enabled   [1] slot (0 motherboard, 1..4 = s1..s4)
//   [2] channel (type-local)   [3] sensor type the rule was written for
//   [4] from_state  [5] to_state (state rules)  [6..9] lo  [10..13] hi  [14..17] dwell (float32)
// An empty rule is 18 zero bytes.

#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/wire.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace hwio::sticker::formats {

inline constexpr std::size_t alarmRuleSize = 18;
inline constexpr std::uint32_t alarmRuleCount = 16;
inline constexpr std::uint32_t alarmRuleFirstField = 3; // alarms.alarm_0
inline constexpr std::uint32_t alarmSlotMotherboard = 0;
inline constexpr std::uint32_t alarmSlotMax = 4;
inline constexpr float alarmDwellMax = 3600.0F; // seconds (RULE_DWELL_MAX_S)

// sensor1_type..sensor4_type: the types the 1-Wire slots s1..s4 expect (0 = none).
using SlotTypes = std::array<std::uint32_t, 4>;

struct AlarmRule {
    std::uint8_t slot = 0;
    std::uint8_t channel = 0;
    std::uint8_t sensorType = sensorTypeMotherboard;
    bool enabled = true;
    std::uint8_t fromState = 0;
    std::uint8_t toState = 1;
    float lo = 0;
    float hi = 0;
    float dwell = 0;

    friend bool operator==(const AlarmRule&, const AlarmRule&) = default;
};

// The 18 bytes (present bit set).
[[nodiscard]] proto::Bytes encodeAlarmRule(const AlarmRule& rule);
// 18 zero bytes: an empty (deleted) rule.
[[nodiscard]] proto::Bytes emptyAlarmRule();
// nullopt for an empty rule (present bit clear) and for a blob that is not 18 bytes (a firmware
// 1.4 rule is never read as a v2 one).
[[nodiscard]] std::optional<AlarmRule> decodeAlarmRule(std::span<const std::byte> raw);
// The field number of rule `index` (0..15) and back (nullopt: not a rule field).
[[nodiscard]] constexpr std::uint32_t alarmRuleField(std::uint32_t index) noexcept {
    return alarmRuleFirstField + index;
}
[[nodiscard]] std::optional<std::uint32_t> alarmRuleIndex(std::uint32_t field) noexcept;

// The firmware's shape checks for a channel of `kind`: 0 <= dwell <= 3600; threshold hi > lo;
// state from/to in {0, 1}; rate 0 <= hi <= 2^32. NaN fails.
[[nodiscard]] bool alarmRuleShapeValid(const AlarmRule& rule, ChannelKind kind) noexcept;
// The same alarm (everything but the enabled flag).
[[nodiscard]] bool alarmRulesDuplicate(const AlarmRule& a, const AlarmRule& b) noexcept;

[[nodiscard]] const SensorTypeInfo* findSensorType(std::uint32_t id) noexcept;
// The type a slot holds now: the motherboard for slot 0, sensorN_type for slot N, else none.
[[nodiscard]] std::uint32_t alarmSlotType(std::uint32_t slot, const SlotTypes& slotTypes) noexcept;
// Slots a rule may target: the motherboard, and each 1-Wire slot whose type is set.
[[nodiscard]] std::vector<std::uint32_t> alarmSlots(const SlotTypes& slotTypes);
// The registry type of a slot (nullptr: untyped, unknown or not fitting the slot).
[[nodiscard]] const SensorTypeInfo* alarmSlotSensorType(std::uint32_t slot,
                                                        const SlotTypes& slotTypes) noexcept;
// The channels of a slot a rule may target (kind not None, no watchdog), in channel order.
[[nodiscard]] std::vector<const SensorChannelInfo*> alarmTargets(std::uint32_t slot,
                                                                 const SlotTypes& slotTypes);
// The rule's slot now expects another sensor type: kept by the firmware, never evaluated.
[[nodiscard]] bool alarmRuleStale(const AlarmRule& rule, const SlotTypes& slotTypes) noexcept;

// ---- history coverage (Manager history_coverage.dart) -----------------------------------------

inline constexpr std::size_t historyFlashPages = 16;
inline constexpr std::size_t historyPageDataBytes = 1757;
inline constexpr std::uint32_t historyIntervalMin = 60;    // interval_report bounds
inline constexpr std::uint32_t historyIntervalMax = 86400; //

// Bytes one record takes for the `history_channels` value (0xFF entries skipped) under the slot
// types: the sum of the channels' history encodings; nullopt when a channel is unknown.
[[nodiscard]] std::optional<std::size_t> historyRecordBytes(std::span<const std::byte> channels,
                                                            const SlotTypes& slotTypes);
// Records the ring buffer holds: 16 pages x floor(1757 / recordBytes), at most 65535; 0 for a
// record larger than a page or of size 0.
[[nodiscard]] std::size_t historyCapacityRecords(std::size_t recordBytes) noexcept;

struct HistoryCoverage {
    std::size_t recordBytes = 0;
    std::size_t records = 0;
    std::uint32_t intervalS = 0;
    [[nodiscard]] std::uint64_t spanSeconds() const noexcept {
        return static_cast<std::uint64_t>(records) * intervalS;
    }
};
// nullopt when there is nothing to estimate (interval outside [60, 86400], no record).
[[nodiscard]] std::optional<HistoryCoverage> historyCoverage(std::size_t recordBytes,
                                                             std::uint32_t intervalReportS);

enum class HistorySpanUnit : std::uint8_t { Hours, Days, Weeks, Months, Years };
struct HistorySpanLabel {
    HistorySpanUnit unit = HistorySpanUnit::Hours;
    std::uint64_t count = 0;
    friend bool operator==(const HistorySpanLabel&, const HistorySpanLabel&) = default;
};
// One round unit: < 2 days hours, < 21 days days, < 90 days weeks, < 730 days months (30 days),
// else years (365 days); rounded half-up.
[[nodiscard]] HistorySpanLabel historySpanLabel(std::uint64_t seconds) noexcept;

} // namespace hwio::sticker::formats
