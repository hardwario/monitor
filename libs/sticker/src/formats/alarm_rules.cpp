#include "hwio/sticker/formats/alarm_rules.h"

#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/wire.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace hwio::sticker::formats {

namespace {

constexpr std::uint8_t flagPresent = 0x01;
constexpr std::uint8_t flagEnabled = 0x02;
constexpr std::size_t maxRecords = 0xFFFF; // the firmware's uint16 record count
constexpr double rateMax = 4294967296.0;   // (float)UINT32_MAX rounds to 2^32

void putFloat(proto::Bytes& out, std::size_t at, float value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    for (std::size_t i = 0; i < 4; ++i) {
        out.at(at + i) = static_cast<std::byte>((bits >> (8U * i)) & 0xFFU);
    }
}

float getFloat(std::span<const std::byte> raw, std::size_t at) {
    std::uint32_t bits = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        bits |= std::to_integer<std::uint32_t>(raw[at + i]) << (8U * i);
    }
    return std::bit_cast<float>(bits);
}

std::uint8_t byteAt(std::span<const std::byte> raw, std::size_t at) {
    return std::to_integer<std::uint8_t>(raw[at]);
}

} // namespace

proto::Bytes encodeAlarmRule(const AlarmRule& rule) {
    proto::Bytes out(alarmRuleSize, std::byte{0});
    out.at(0) = static_cast<std::byte>(flagPresent | (rule.enabled ? flagEnabled : 0U));
    out.at(1) = static_cast<std::byte>(rule.slot);
    out.at(2) = static_cast<std::byte>(rule.channel);
    out.at(3) = static_cast<std::byte>(rule.sensorType);
    out.at(4) = static_cast<std::byte>(rule.fromState);
    out.at(5) = static_cast<std::byte>(rule.toState);
    putFloat(out, 6, rule.lo);
    putFloat(out, 10, rule.hi);
    putFloat(out, 14, rule.dwell);
    return out;
}

proto::Bytes emptyAlarmRule() { return proto::Bytes(alarmRuleSize, std::byte{0}); }

std::optional<AlarmRule> decodeAlarmRule(std::span<const std::byte> raw) {
    if (raw.size() != alarmRuleSize || (byteAt(raw, 0) & flagPresent) == 0) {
        return std::nullopt;
    }
    return AlarmRule{.slot = byteAt(raw, 1),
                     .channel = byteAt(raw, 2),
                     .sensorType = byteAt(raw, 3),
                     .enabled = (byteAt(raw, 0) & flagEnabled) != 0,
                     .fromState = byteAt(raw, 4),
                     .toState = byteAt(raw, 5),
                     .lo = getFloat(raw, 6),
                     .hi = getFloat(raw, 10),
                     .dwell = getFloat(raw, 14)};
}

std::optional<std::uint32_t> alarmRuleIndex(std::uint32_t field) noexcept {
    if (field < alarmRuleFirstField || field >= alarmRuleFirstField + alarmRuleCount) {
        return std::nullopt;
    }
    return field - alarmRuleFirstField;
}

bool alarmRuleShapeValid(const AlarmRule& rule, ChannelKind kind) noexcept {
    const bool dwellInRange = rule.dwell >= 0.0F && rule.dwell <= alarmDwellMax; // NaN fails
    if (!dwellInRange) {
        return false;
    }
    switch (kind) {
    case ChannelKind::Threshold:
        return rule.hi > rule.lo;
    case ChannelKind::State:
        return rule.fromState <= 1 && rule.toState <= 1;
    case ChannelKind::Rate:
        return rule.hi >= 0.0F && static_cast<double>(rule.hi) <= rateMax;
    case ChannelKind::None:
        return false;
    }
    return false;
}

bool alarmRulesDuplicate(const AlarmRule& a, const AlarmRule& b) noexcept {
    const proto::Bytes left = encodeAlarmRule(a);
    const proto::Bytes right = encodeAlarmRule(b);
    return std::equal(left.begin() + 1, left.end(), right.begin() + 1, right.end());
}

const SensorTypeInfo* findSensorType(std::uint32_t id) noexcept {
    const std::span<const SensorTypeInfo> types = sensorTypes();
    const auto it = std::ranges::find(types, id, &SensorTypeInfo::id);
    return it == types.end() ? nullptr : &*it;
}

std::uint32_t alarmSlotType(std::uint32_t slot, const SlotTypes& slotTypes) noexcept {
    if (slot == alarmSlotMotherboard) {
        return sensorTypeMotherboard;
    }
    if (slot > alarmSlotMax) {
        return sensorTypeNone;
    }
    return slotTypes.at(slot - 1);
}

std::vector<std::uint32_t> alarmSlots(const SlotTypes& slotTypes) {
    std::vector<std::uint32_t> slots{alarmSlotMotherboard};
    for (std::uint32_t slot = 1; slot <= alarmSlotMax; ++slot) {
        if (alarmSlotType(slot, slotTypes) != sensorTypeNone) {
            slots.push_back(slot);
        }
    }
    return slots;
}

const SensorTypeInfo* alarmSlotSensorType(std::uint32_t slot, const SlotTypes& slotTypes) noexcept {
    const SensorTypeInfo* type = findSensorType(alarmSlotType(slot, slotTypes));
    if (type == nullptr) {
        return nullptr;
    }
    // The motherboard type only in slot 0, the 1-Wire types only in s1..s4.
    const bool fits = (slot == alarmSlotMotherboard) == (type->id == sensorTypeMotherboard);
    return fits ? type : nullptr;
}

std::vector<const SensorChannelInfo*> alarmTargets(std::uint32_t slot, const SlotTypes& slotTypes) {
    std::vector<const SensorChannelInfo*> targets;
    const SensorTypeInfo* type = alarmSlotSensorType(slot, slotTypes);
    if (type == nullptr) {
        return targets;
    }
    for (const SensorChannelInfo& channel : type->channels) {
        if (channel.kind != ChannelKind::None && !channel.alarmWatchdog) {
            targets.push_back(&channel);
        }
    }
    return targets;
}

bool alarmRuleStale(const AlarmRule& rule, const SlotTypes& slotTypes) noexcept {
    return rule.sensorType != alarmSlotType(rule.slot, slotTypes);
}

std::optional<std::size_t> historyRecordBytes(std::span<const std::byte> channels,
                                              const SlotTypes& slotTypes) {
    std::size_t size = 0;
    for (const std::byte b : channels) {
        const auto entry = std::to_integer<std::uint32_t>(b);
        if (entry == historyUnusedEntry) {
            continue;
        }
        const std::uint32_t slot = entry >> 5U;
        const SensorTypeInfo* type = alarmSlotSensorType(slot, slotTypes);
        const SensorChannelInfo* channel =
            type != nullptr ? findSensorChannel(type->id, entry & 0x1FU) : nullptr;
        if (channel == nullptr) {
            return std::nullopt;
        }
        size += historyEncodingSize(channel->encoding);
    }
    return size;
}

std::size_t historyCapacityRecords(std::size_t recordBytes) noexcept {
    if (recordBytes == 0) {
        return 0;
    }
    return std::min(historyFlashPages * (historyPageDataBytes / recordBytes), maxRecords);
}

std::optional<HistoryCoverage> historyCoverage(std::size_t recordBytes,
                                               std::uint32_t intervalReportS) {
    if (intervalReportS < historyIntervalMin || intervalReportS > historyIntervalMax) {
        return std::nullopt;
    }
    const std::size_t records = historyCapacityRecords(recordBytes);
    if (records == 0) {
        return std::nullopt;
    }
    return HistoryCoverage{
        .recordBytes = recordBytes, .records = records, .intervalS = intervalReportS};
}

HistorySpanLabel historySpanLabel(std::uint64_t seconds) noexcept {
    constexpr std::uint64_t hour = 3600;
    constexpr std::uint64_t day = 24 * hour;
    HistorySpanUnit unit = HistorySpanUnit::Years;
    std::uint64_t unitSeconds = 365 * day;
    if (seconds < 2 * day) {
        unit = HistorySpanUnit::Hours;
        unitSeconds = hour;
    } else if (seconds < 21 * day) {
        unit = HistorySpanUnit::Days;
        unitSeconds = day;
    } else if (seconds < 90 * day) {
        unit = HistorySpanUnit::Weeks;
        unitSeconds = 7 * day;
    } else if (seconds < 730 * day) {
        unit = HistorySpanUnit::Months;
        unitSeconds = 30 * day;
    }
    return HistorySpanLabel{.unit = unit,
                            .count = ((seconds * 2) + unitSeconds) / (2 * unitSeconds)};
}

} // namespace hwio::sticker::formats
