#pragma once

// STICKER sensor history (plan 0041 step 8, ADR-0350): the `history_channels` setting, the
// history part of the sensor-type registry, decoding a firmware v2.0.0 HistoryFrame into columns
// and records, and the history CSV export. Ports of the Manager's history_channels.dart,
// history_frame.dart, sensor_types.dart (history encodings only) and history_csv.dart.
//
// The registry table is written by hand from the firmware's app/src/app_sensor_types.yaml
// (version 1, sticker-firmware v2.0.0, the copy vendored in the Manager's
// assets/schema/app_sensor_types.yaml): type ids and channel numbers are append-only there.

#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::sticker::formats {

// ---- history_channels (application.history_channels, 24 bytes) -------------------------------

// One byte per entry, `slot << 5 | channel`; 0xFF = unused (skipped, not a terminator).
inline constexpr std::size_t historyChannelsSize = 24;
inline constexpr std::uint8_t historyUnusedEntry = 0xFF;
inline constexpr std::uint32_t historyMaxSlot = 4;

struct V1HistoryMigration {
    proto::Bytes channels;         // the 24 bytes
    std::uint32_t droppedBits = 0; // set v1 bits that named no channel (19..31); 0 = lossless
};
// The v1 `history_sensors` bitmask (firmware 1.4) as v2 entries in v1 bit order.
[[nodiscard]] V1HistoryMigration historyChannelsFromV1Mask(std::uint32_t mask);

// A `history_channels` value of any length read the way the firmware reads it (0xFF skipped,
// duplicates and slots above 4 dropped, at most 24 entries) and re-encoded compact as 24 bytes.
// nullopt for an empty value (which must never be written: nanopb reads it as 24 x 0x00).
[[nodiscard]] std::optional<proto::Bytes>
normalizeHistoryChannels(std::span<const std::byte> value);

// ---- sensor-type registry (history and alarm parts) --------------------------------------------

enum class HistoryEncoding : std::uint8_t { U8, I16, U16, I32, U32 };
[[nodiscard]] std::size_t historyEncodingSize(HistoryEncoding encoding) noexcept;

// The registry `kind` of a channel: how an alarm rule on it is read (alarm_rules.h); None = no
// alarm target.
enum class ChannelKind : std::uint8_t { None, Threshold, State, Rate };

struct SensorChannelInfo {
    std::uint32_t channel = 0;
    std::string_view name;     // shell / decoder name ("temperature", "hall-left-count")
    std::string_view label;    // English label of the registry
    std::string_view quantity; // "temperature", "count", ...
    std::string_view unit;     // registry unit ("degC", "%RH", "pulses", ...)
    HistoryEncoding encoding = HistoryEncoding::U8;
    double scale = 1.0;   // history value = round(physical * scale)
    bool counter = false; // exact integer
    // Alarm part of the registry (plan 0042 step 5, the alarm wizard; Manager sensor_types.dart).
    ChannelKind kind = ChannelKind::None;
    bool momentary = false;     // a momentary state (PIR / accelerometer motion)
    bool alarmWatchdog = false; // alarm_only_watchdog: a built-in watchdog, no rule target
};

struct SensorTypeInfo {
    std::uint32_t id = 0; // 1 motherboard (slot 0), 2 dallas, 3 machine-probe
    std::string_view name;
    std::span<const SensorChannelInfo> channels;
};

inline constexpr std::uint32_t sensorTypeNone = 0;
inline constexpr std::uint32_t sensorTypeMotherboard = 1;

[[nodiscard]] std::span<const SensorTypeInfo> sensorTypes() noexcept;
[[nodiscard]] const SensorChannelInfo* findSensorChannel(std::uint32_t typeId,
                                                         std::uint32_t channel) noexcept;
// Display symbol of a registry unit: "degC" -> "°C", "%RH" -> "%", "m/s2" -> "m/s²"; no symbol
// for bool, pulses, events and enum.
[[nodiscard]] std::string_view unitSymbol(std::string_view unit) noexcept;
// Decimals a value of the quantity is shown with (Manager HistoryQuantity.decimals).
[[nodiscard]] int quantityDecimals(std::string_view quantity) noexcept;

// ---- HistoryFrame decode ----------------------------------------------------------------------

struct HistoryColumn {
    std::uint32_t entry = 0; // the history_channels byte
    std::uint32_t slot = 0;  // 0 motherboard, 1..4 1-Wire slot sN
    std::uint32_t sensorType = 0;
    std::string name;        // firmware shell name: "temperature", "s1-temperature"
    std::string channelName; // registry channel name
    std::string label;       // registry English label
    std::string unit;        // display unit symbol, may be empty
    int decimals = 0;

    // The value with the column's decimals ("21.5").
    [[nodiscard]] std::string format(double value) const;
    friend bool operator==(const HistoryColumn&, const HistoryColumn&) = default;
};

struct HistoryRecord {
    // t0_unix + index * interval_s: UTC seconds when the frame's clock is synced, else seconds
    // from the buffer's base time.
    std::int64_t time = 0;
    std::vector<std::optional<double>> values; // one per column; nullopt = absent
    friend bool operator==(const HistoryRecord&, const HistoryRecord&) = default;
};

enum class HistoryLayout : std::uint8_t {
    Channels, // firmware v2.0.0 `channels`
    Legacy,   // no `channels`: the firmware 1.4 fixed layout, which Monitor does not decode
    Unknown,  // a column the registry cannot resolve: the record size is unknown
};

struct DecodedHistoryFrame {
    HistoryLayout layout = HistoryLayout::Channels;
    std::uint32_t frameIndex = 0;
    std::uint32_t frameCount = 0;
    std::uint32_t intervalS = 0;
    std::uint32_t t0 = 0;
    bool timeAbsolute = false; // time_synced, else t0 > 1 000 000 000
    std::optional<std::uint32_t> nextOrd;
    std::optional<bool> hasMore;
    std::vector<HistoryColumn> columns;
    std::vector<HistoryRecord> records; // a trailing partial record is ignored
};

[[nodiscard]] DecodedHistoryFrame decodeHistoryFrame(const proto::HistoryFrame& frame);

// The history CSV (Manager history_csv.dart): a `time` column, then one column per channel
// headed `<name> (<unit>)` (or `<name>` without a unit), one row per record in the given order.
// Columns of several frames are merged by entry and slot type in first-seen order; a value a
// record does not have is an empty cell, never a zero. Time is ISO 8601 UTC
// ("2026-11-06T10:00:00Z") for a synced clock, else the seconds from the buffer's base time.
// CRLF line endings.
[[nodiscard]] std::string buildHistoryCsv(std::span<const DecodedHistoryFrame> frames);

} // namespace hwio::sticker::formats
