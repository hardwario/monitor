#include "hwio/sticker/formats/history.h"

#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"

#include <QDateTime>
#include <QTimeZone>
#include <QtCore/qnamespace.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker::formats {

namespace {

using enum HistoryEncoding;

// clang-format off
// app_sensor_types.yaml version 1 (sticker-firmware v2.0.0): ch, name, label, quantity, unit,
// history [encoding, scale], counter, alarm kind, momentary, alarm_only_watchdog.
constexpr std::array motherboardChannels{
    SensorChannelInfo{.channel = 0, .name = "temperature", .label = "Temperature (SHT4x)", .quantity = "temperature", .unit = "degC", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 1, .name = "humidity", .label = "Relative humidity (SHT4x)", .quantity = "humidity", .unit = "%RH", .encoding = U8, .scale = 2, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 2, .name = "pressure", .label = "Pressure (MPL3115A2)", .quantity = "pressure", .unit = "hPa", .encoding = U16, .scale = 10, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 3, .name = "illuminance", .label = "Illuminance (OPT3001)", .quantity = "illuminance", .unit = "lx", .encoding = U16, .scale = 0.5, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 4, .name = "temperature-baro", .label = "Temperature (MPL3115A2)", .quantity = "temperature", .unit = "degC", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 5, .name = "hall-left-state", .label = "Hall left — state", .quantity = "state", .unit = "bool", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::State, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 6, .name = "hall-left-count", .label = "Hall left — pulse count", .quantity = "count", .unit = "pulses", .encoding = U32, .scale = 1, .counter = true, .kind = ChannelKind::Rate, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 7, .name = "hall-right-state", .label = "Hall right — state", .quantity = "state", .unit = "bool", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::State, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 8, .name = "hall-right-count", .label = "Hall right — pulse count", .quantity = "count", .unit = "pulses", .encoding = U32, .scale = 1, .counter = true, .kind = ChannelKind::Rate, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 9, .name = "input-a-state", .label = "Input A — state", .quantity = "state", .unit = "bool", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::State, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 10, .name = "input-a-count", .label = "Input A — pulse count (digital / pulse)", .quantity = "count", .unit = "pulses", .encoding = U32, .scale = 1, .counter = true, .kind = ChannelKind::Rate, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 11, .name = "input-a-voltage", .label = "Input A — voltage", .quantity = "voltage", .unit = "V", .encoding = U16, .scale = 1000, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 12, .name = "input-b-state", .label = "Input B — state", .quantity = "state", .unit = "bool", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::State, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 13, .name = "input-b-count", .label = "Input B — pulse count (digital / pulse)", .quantity = "count", .unit = "pulses", .encoding = U32, .scale = 1, .counter = true, .kind = ChannelKind::Rate, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 14, .name = "input-b-voltage", .label = "Input B — voltage", .quantity = "voltage", .unit = "V", .encoding = U16, .scale = 1000, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 15, .name = "pir-motion", .label = "PIR — motion", .quantity = "state", .unit = "bool", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::State, .momentary = true, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 16, .name = "pir-count", .label = "PIR — motion count", .quantity = "count", .unit = "events", .encoding = U32, .scale = 1, .counter = true, .kind = ChannelKind::Rate, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 17, .name = "accel-motion", .label = "Accelerometer — motion", .quantity = "state", .unit = "bool", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::State, .momentary = true, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 18, .name = "accel-count", .label = "Accelerometer — motion count", .quantity = "count", .unit = "events", .encoding = U32, .scale = 1, .counter = true, .kind = ChannelKind::Rate, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 19, .name = "accel-orientation", .label = "Accelerometer — orientation (1..6)", .quantity = "orientation", .unit = "enum", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::None, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 20, .name = "battery-voltage", .label = "Battery voltage", .quantity = "voltage", .unit = "V", .encoding = U16, .scale = 1000, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = true},
    SensorChannelInfo{.channel = 21, .name = "altitude", .label = "Altitude (MPL3115A2)", .quantity = "altitude", .unit = "m", .encoding = I16, .scale = 1, .counter = false, .kind = ChannelKind::None, .momentary = false, .alarmWatchdog = false},
};
constexpr std::array dallasChannels{
    SensorChannelInfo{.channel = 0, .name = "temperature", .label = "Temperature", .quantity = "temperature", .unit = "degC", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
};
constexpr std::array machineProbeChannels{
    SensorChannelInfo{.channel = 0, .name = "temperature", .label = "Temperature (SHT)", .quantity = "temperature", .unit = "degC", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 1, .name = "humidity", .label = "Relative humidity (SHT)", .quantity = "humidity", .unit = "%RH", .encoding = U8, .scale = 2, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 2, .name = "temperature-aux", .label = "Temperature (TMP112)", .quantity = "temperature", .unit = "degC", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 3, .name = "illuminance", .label = "Illuminance (OPT3001)", .quantity = "illuminance", .unit = "lx", .encoding = U16, .scale = 0.5, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 4, .name = "magnetic-field", .label = "Magnetic field (Si7210)", .quantity = "magnetic_field", .unit = "mT", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 5, .name = "tilt", .label = "Tilt alert (LIS2DH12)", .quantity = "tilt", .unit = "bool", .encoding = U8, .scale = 1, .counter = false, .kind = ChannelKind::State, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 6, .name = "accel-x", .label = "Acceleration X (LIS2DH12)", .quantity = "acceleration", .unit = "m/s2", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 7, .name = "accel-y", .label = "Acceleration Y (LIS2DH12)", .quantity = "acceleration", .unit = "m/s2", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
    SensorChannelInfo{.channel = 8, .name = "accel-z", .label = "Acceleration Z (LIS2DH12)", .quantity = "acceleration", .unit = "m/s2", .encoding = I16, .scale = 100, .counter = false, .kind = ChannelKind::Threshold, .momentary = false, .alarmWatchdog = false},
};
constexpr std::array sensorTypeTable{
    SensorTypeInfo{.id = 1, .name = "motherboard", .channels = motherboardChannels},
    SensorTypeInfo{.id = 2, .name = "dallas", .channels = dallasChannels},
    SensorTypeInfo{.id = 3, .name = "machine-probe", .channels = machineProbeChannels},
};

// v1 history_sensors bit -> (slot, channel) (Manager kV1HistorySensorBits, firmware 306cdea
// enum app_history_sensor).
constexpr std::array<std::pair<std::uint8_t, std::uint8_t>, 19> v1HistoryBits{{
    {0, 0}, {0, 1},                                  // temperature, humidity
    {1, 0}, {1, 1}, {2, 0}, {2, 1}, {3, 0}, {3, 1}, {4, 0}, {4, 1}, // sN-temp, sN-hum
    {0, 6}, {0, 8}, {0, 10}, {0, 13}, {0, 16},       // hall-left/right, input-a/b, motion counters
    {0, 2}, {0, 3}, {0, 19}, {0, 18},                // pressure, illuminance, orientation, accel
}};
// clang-format on

std::uint32_t sentinel(HistoryEncoding encoding) {
    switch (encoding) {
    case U8:
        return 0xFFU;
    case I16:
        return 0x7FFFU;
    case U16:
        return 0xFFFFU;
    case I32:
        return 0x7FFFFFFFU;
    case U32:
        return 0xFFFFFFFFU;
    }
    return 0;
}

bool isSigned(HistoryEncoding encoding) { return encoding == I16 || encoding == I32; }

std::optional<double> decodeValue(const SensorChannelInfo& channel, std::uint32_t raw) {
    if (raw == sentinel(channel.encoding)) {
        return std::nullopt;
    }
    std::int64_t value = raw;
    if (isSigned(channel.encoding)) {
        const std::size_t bits = historyEncodingSize(channel.encoding) * 8;
        if (value >= (std::int64_t{1} << (bits - 1))) {
            value -= std::int64_t{1} << bits;
        }
    }
    if (channel.counter) {
        return static_cast<double>(value);
    }
    return static_cast<double>(value) / channel.scale;
}

struct ResolvedColumn {
    HistoryColumn column;
    const SensorChannelInfo* channel = nullptr;
};

std::optional<std::vector<ResolvedColumn>> resolveColumns(const proto::HistoryFrame& frame) {
    std::vector<ResolvedColumn> columns;
    for (const std::byte b : frame.channels) {
        const auto entry = std::to_integer<std::uint32_t>(b);
        const std::uint32_t slot = entry >> 5U;
        const std::uint32_t ch = entry & 0x1FU;
        std::uint32_t typeId = sensorTypeMotherboard;
        if (slot != 0) {
            typeId = slot <= frame.w1Types.size()
                         ? std::to_integer<std::uint32_t>(frame.w1Types[slot - 1])
                         : sensorTypeNone;
        }
        const SensorChannelInfo* channel = findSensorChannel(typeId, ch);
        if (channel == nullptr || (slot != 0 && typeId == sensorTypeMotherboard)) {
            return std::nullopt;
        }
        HistoryColumn column{
            .entry = entry,
            .slot = slot,
            .sensorType = typeId,
            .name =
                slot == 0 ? std::string(channel->name) : std::format("s{}-{}", slot, channel->name),
            .channelName = std::string(channel->name),
            .label = std::string(channel->label),
            .unit = std::string(unitSymbol(channel->unit)),
            .decimals = channel->counter ? 0 : quantityDecimals(channel->quantity),
        };
        columns.push_back(ResolvedColumn{.column = std::move(column), .channel = channel});
    }
    return columns;
}

std::string formatTime(std::int64_t time, bool absolute) {
    if (!absolute) {
        return std::to_string(time);
    }
    return QDateTime::fromSecsSinceEpoch(time, QTimeZone::UTC).toString(Qt::ISODate).toStdString();
}

} // namespace

V1HistoryMigration historyChannelsFromV1Mask(std::uint32_t mask) {
    V1HistoryMigration out;
    out.channels.assign(historyChannelsSize, std::byte{historyUnusedEntry});
    std::size_t n = 0;
    for (std::uint32_t bit = 0; bit < 32; ++bit) {
        if ((mask & (1U << bit)) == 0) {
            continue;
        }
        if (bit >= v1HistoryBits.size()) {
            out.droppedBits |= 1U << bit;
            continue;
        }
        const auto [slot, ch] = v1HistoryBits.at(bit);
        out.channels.at(n++) = static_cast<std::byte>((slot << 5U) | ch);
    }
    return out;
}

std::optional<proto::Bytes> normalizeHistoryChannels(std::span<const std::byte> value) {
    if (value.empty()) {
        return std::nullopt;
    }
    proto::Bytes out(historyChannelsSize, std::byte{historyUnusedEntry});
    std::set<std::uint32_t> seen;
    std::size_t n = 0;
    for (const std::byte b : value) {
        if (n == historyChannelsSize) {
            break;
        }
        const auto entry = std::to_integer<std::uint32_t>(b);
        if (entry == historyUnusedEntry || (entry >> 5U) > historyMaxSlot ||
            !seen.insert(entry).second) {
            continue;
        }
        out.at(n++) = b;
    }
    return out;
}

std::size_t historyEncodingSize(HistoryEncoding encoding) noexcept {
    switch (encoding) {
    case U8:
        return 1;
    case I16:
    case U16:
        return 2;
    case I32:
    case U32:
        return 4;
    }
    return 1;
}

std::span<const SensorTypeInfo> sensorTypes() noexcept { return sensorTypeTable; }

const SensorChannelInfo* findSensorChannel(std::uint32_t typeId, std::uint32_t channel) noexcept {
    // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
    const auto type = std::ranges::find(sensorTypeTable, typeId, &SensorTypeInfo::id);
    if (type == sensorTypeTable.end()) {
        return nullptr;
    }
    const auto it = std::ranges::find(type->channels, channel, &SensorChannelInfo::channel);
    return it == type->channels.end() ? nullptr : &*it;
}

std::string_view unitSymbol(std::string_view unit) noexcept {
    if (unit == "degC") {
        return "°C";
    }
    if (unit == "%RH") {
        return "%";
    }
    if (unit == "m/s2") {
        return "m/s²";
    }
    if (unit == "bool" || unit == "pulses" || unit == "events" || unit == "enum") {
        return {};
    }
    return unit;
}

int quantityDecimals(std::string_view quantity) noexcept {
    if (quantity == "temperature" || quantity == "pressure") {
        return 1;
    }
    if (quantity == "voltage" || quantity == "magnetic_field" || quantity == "acceleration") {
        return 2;
    }
    return 0;
}

std::string HistoryColumn::format(double value) const {
    return std::format("{:.{}f}", value, decimals);
}

DecodedHistoryFrame decodeHistoryFrame(const proto::HistoryFrame& frame) {
    DecodedHistoryFrame out;
    out.frameIndex = frame.frameIndex;
    out.frameCount = frame.frameCount;
    out.intervalS = frame.intervalS;
    out.t0 = frame.t0Unix;
    out.timeAbsolute = frame.timeSynced.value_or(frame.t0Unix > 1'000'000'000U);
    out.nextOrd = frame.nextOrd;
    out.hasMore = frame.hasMore;
    if (frame.channels.empty()) {
        out.layout = HistoryLayout::Legacy;
        return out;
    }
    auto columns = resolveColumns(frame);
    if (!columns) {
        out.layout = HistoryLayout::Unknown;
        return out;
    }
    std::size_t recordSize = 0;
    for (const ResolvedColumn& c : *columns) {
        recordSize += historyEncodingSize(c.channel->encoding);
    }
    for (const ResolvedColumn& c : *columns) {
        out.columns.push_back(c.column);
    }
    if (recordSize == 0) {
        return out;
    }
    const std::span<const std::byte> samples = frame.samples;
    std::size_t index = 0;
    for (std::size_t pos = 0; pos + recordSize <= samples.size(); ++index) {
        HistoryRecord record;
        record.time = static_cast<std::int64_t>(frame.t0Unix) +
                      (static_cast<std::int64_t>(index) * frame.intervalS);
        for (const ResolvedColumn& c : *columns) {
            const std::size_t size = historyEncodingSize(c.channel->encoding);
            std::uint32_t raw = 0;
            for (std::size_t i = size; i-- > 0;) {
                raw = (raw << 8U) | std::to_integer<std::uint32_t>(samples[pos + i]);
            }
            pos += size;
            record.values.push_back(decodeValue(*c.channel, raw));
        }
        out.records.push_back(std::move(record));
    }
    return out;
}

std::string buildHistoryCsv(std::span<const DecodedHistoryFrame> frames) {
    // Columns of all frames, merged by (entry, sensor type) in first-seen order.
    std::vector<HistoryColumn> columns;
    const auto columnIndex = [&](const HistoryColumn& c) -> std::size_t {
        const auto it = std::ranges::find_if(columns, [&](const HistoryColumn& x) {
            return x.entry == c.entry && x.sensorType == c.sensorType;
        });
        if (it != columns.end()) {
            return static_cast<std::size_t>(it - columns.begin());
        }
        columns.push_back(c);
        return columns.size() - 1;
    };
    std::vector<std::vector<std::size_t>> frameColumns;
    frameColumns.reserve(frames.size());
    for (const DecodedHistoryFrame& frame : frames) {
        std::vector<std::size_t> map;
        map.reserve(frame.columns.size());
        for (const HistoryColumn& c : frame.columns) {
            map.push_back(columnIndex(c));
        }
        frameColumns.push_back(std::move(map));
    }

    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> header{"time"};
    for (const HistoryColumn& c : columns) {
        header.push_back(c.unit.empty() ? c.name : std::format("{} ({})", c.name, c.unit));
    }
    rows.push_back(std::move(header));
    for (std::size_t f = 0; f < frames.size(); ++f) {
        const DecodedHistoryFrame& frame = frames[f];
        for (const HistoryRecord& record : frame.records) {
            std::vector<std::string> row(columns.size() + 1);
            row[0] = formatTime(record.time, frame.timeAbsolute);
            for (std::size_t k = 0; k < record.values.size() && k < frameColumns[f].size(); ++k) {
                const std::size_t col = frameColumns[f][k];
                if (const auto& value = record.values[k]) {
                    row[col + 1] = columns[col].format(*value);
                }
            }
            rows.push_back(std::move(row));
        }
    }
    return encodeCsv(rows);
}

} // namespace hwio::sticker::formats
