#pragma once

// Migration of STICKER configurations stored by older Manager / firmware versions to the
// firmware v2.0.0 settings (plan 0041 step 8, ADR-0350), a port of the Manager's
// config_v2_migration.dart and config_json_migrations.dart, in both stored forms: the binary
// AppConfigMessage of a template payload and the proto3 JSON of config files.
//
//   sensors cap_pir_detector (7) / cap_buzzer (19) / cap_input_a (3) / cap_input_b (4)
//     -> cap_gpio_mode (27), cap_gpio_input_a (28), cap_gpio_input_b (29)
//        (PIR beats the buzzer, either beats the inputs, as firmware 1.4 ran)
//   application history_sensors (5, v1 bitmask) -> history_channels (9)
//   alarms alarm_0..15 with a 17-byte v1 rule -> dropped (set up again)
//   lorawan JSON names mode, linkCheckInterval, linkCheckFailRejoin -> radioMode,
//     radioLinkCheckInterval, radioLinkCheckFailRejoin
//
// Every change the user should hear about is a ConfigNote, shown before anything is written.

#include "hwio/sticker/proto/wire.h"

#include <QJsonObject>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::sticker::formats {

enum class ConfigNoteKind : std::uint8_t {
    // The Manager's ConfigMigrationNote values (persisted by id in templates).
    GpioConverted,
    GpioBuzzerDroppedForPir,
    GpioInputsInactive,
    GpioOwnerUnknown,
    HistorySensorsDropped,
    AlarmRulesDropped,
    HistorySensorsConverted,
    HistorySensorsPartlyConverted,
    // Monitor: a field of the file that is not a v2.0.0 setting (or a key or identity field that
    // files never carry) was ignored; `field` names it.
    UnknownFieldIgnored,
};

struct ConfigNote {
    ConfigNoteKind kind = ConfigNoteKind::GpioConverted;
    std::string field; // UnknownFieldIgnored: "lorawan.foo"; empty otherwise
    friend bool operator==(const ConfigNote&, const ConfigNote&) = default;
};

// The Manager's note names ("gpioConverted", ...; "unknownFieldIgnored" for Monitor's own).
[[nodiscard]] std::string_view configNoteId(ConfigNoteKind kind) noexcept;
[[nodiscard]] std::optional<ConfigNoteKind> configNoteFromId(std::string_view id) noexcept;
// Human-readable, translated text of a note.
[[nodiscard]] std::string configNoteText(const ConfigNote& note);
// Appends `note` unless it is already in `notes` (first-seen order, no duplicates).
void addConfigNote(std::vector<ConfigNote>& notes, ConfigNote note);

// Rewrites a (partial) serialized AppConfigMessage for firmware v2.0.0. A payload with no v1-only
// field, or one that is not well-formed protobuf, comes back unchanged without notes. A section
// left empty by the rewrite is dropped.
[[nodiscard]] proto::Bytes migrateConfigPayload(std::span<const std::byte> payload,
                                                std::vector<ConfigNote>& notes);

// Rewrites a proto3-JSON AppConfigMessage ({"lorawan": {...}, ...}): the lorawan renames, then
// the same rules as migrateConfigPayload by JSON name (lowerCamelCase and snake_case accepted).
[[nodiscard]] QJsonObject migrateConfigJson(const QJsonObject& config,
                                            std::vector<ConfigNote>& notes);

} // namespace hwio::sticker::formats
