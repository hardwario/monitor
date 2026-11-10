#pragma once

// A STICKER configuration (proto::ConfigValues) in the two forms the Manager app stores it
// (plan 0041 step 8, ADR-0350):
//
// - proto3 JSON of AppConfigMessage: {"lorawan": {"region": "EU868", "subBand": 2, ...},
//   "application": {...}, "sensors": {...}, "alarms": {...}, "p2p": {...}}. Field names are the
//   proto3 JSON (lowerCamelCase) names of the proto fields; reading also accepts the proto
//   (snake_case) names. Enums by name, bytes as base64, bools, uint32 as numbers.
// - the serialized AppConfigMessage (template payloads): sub-messages lorawan 5, application 6,
//   sensors 7, alarms 8, p2p 11.
//
// Name mapping (Manager file -> Monitor setting): group key + proto JSON name -> the setting of
// config_schema.h with that group and protoName, e.g. "lorawan"."subBand" (proto `sub_band`) ->
// lorawan.lrw_sub_band, "application"."intervalReport" -> application.interval_report,
// "alarms"."alarm0" -> alarms.alarm_0. settingJsonName() / findSettingByJsonName() implement it.

#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"

#include <QJsonObject>
#include <QJsonValue>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::sticker::formats {

// The AppConfigMessage field number of a group (5 lorawan, 6 application, 7 sensors, 8 alarms,
// 11 p2p).
[[nodiscard]] std::uint32_t appConfigField(proto::ConfigGroup group) noexcept;

// "subBand" for lorawan.lrw_sub_band.
[[nodiscard]] std::string settingJsonName(const Setting& setting);
// The on-wire setting of `group` whose proto3 JSON name or proto name is `name`; nullptr if none.
[[nodiscard]] const Setting* findSettingByJsonName(proto::ConfigGroup group,
                                                   std::string_view name) noexcept;
// The on-wire settings of a group in field-number order.
[[nodiscard]] std::vector<const Setting*> groupSettings(proto::ConfigGroup group);

// One value as proto3 JSON writes it / as the Manager's CSV cells write it ("US915", "true",
// "900", upper-case hex for bytes).
[[nodiscard]] QJsonValue settingToJson(const Setting& setting, const proto::FieldValue& value);
[[nodiscard]] std::string settingToCell(const Setting& setting, const proto::FieldValue& value);

struct JsonExportOptions {
    // Leave out the LoRaWAN keys (nwkkey, appkey, nwkskey, appskey: Setting::secret), as every
    // Manager config export does.
    bool withoutSecrets = true;
};
[[nodiscard]] QJsonObject configToProto3Json(const proto::ConfigValues& config,
                                             JsonExportOptions options = {});

// Reads proto3 JSON (migrate it with migrateConfigJson first). A group or field that is not a
// v2.0.0 setting is ignored with an UnknownFieldIgnored note; history_channels is normalised to
// its 24 bytes (an empty value is left out). Error: usage.invalid_argument (a value of the wrong
// type or out of range; the setting in the message).
[[nodiscard]] Result<proto::ConfigValues> configFromProto3Json(const QJsonObject& json,
                                                               std::vector<ConfigNote>& notes);

// The serialized AppConfigMessage of `config` (fields in group and field-number order).
[[nodiscard]] proto::Bytes encodeAppConfig(const proto::ConfigValues& config);
// Decodes a serialized AppConfigMessage. Unknown root fields (an old identity field such as
// secret_key 2 or serial_number 3) and unknown group fields are ignored with a note. Error:
// usage.invalid_argument (not well-formed protobuf, a value of the wrong wire type or out of
// range).
[[nodiscard]] Result<proto::ConfigValues> decodeAppConfig(std::span<const std::byte> payload,
                                                          std::vector<ConfigNote>& notes);

// Pretty JSON text with the keys of every object in the order the Manager writes them
// (identity first, config groups and fields in field-number order), indented by two spaces
// (Dart JsonEncoder.withIndent('  ')). Used by every JSON writer of formats/.
[[nodiscard]] std::string toPrettyJson(const QJsonValue& value);

} // namespace hwio::sticker::formats
