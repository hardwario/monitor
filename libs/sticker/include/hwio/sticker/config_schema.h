#pragma once

// The STICKER settings schema: the 75 parameters of app_config.yml v2.0.0 (sticker-firmware
// df27e86, vendored in libs/sticker/schema; plan 0041, ADR-0343). Written by hand into
// config_schema.cpp from the YAML and checked against its reviewed JSON conversion by a test.
//
// A setting is addressed as "<group>.<name>" ("lorawan.lrw_region", "application.interval_report")
// or by its unique name alone. The five root identity fields (secret_key, serial_number,
// nonce_counter, claim_token, vendor_token) are listed for completeness but are not on the config
// wire (`onWire` false): they can never be read or written with get_config / set_param.

#include "hwio/core/result.h"
#include "hwio/sticker/proto/messages.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hwio::sticker {

enum class SettingType : std::uint8_t {
    Bool,
    Uint, // yml int / uint8 / uint32: proto uint32
    Enum,
    Bytes,
};

struct EnumValue {
    std::string_view name; // proto / yml name ("EU868")
    std::uint32_t value = 0;
    std::string_view shell; // shell spelling ("eu868")
};

struct Setting {
    std::string_view name;                   // app_config.yml name ("lrw_region")
    std::string_view protoName;              // field name in the group message ("region")
    std::optional<proto::ConfigGroup> group; // nullopt: root identity field
    std::uint32_t field = 0;                 // proto field number (proto_id)
    bool onWire = true;                      // false: proto_field: false (root identity)
    SettingType type = SettingType::Uint;
    std::string_view yamlType; // "int", "uint8", "uint32", "bool", "enum", "bytes"
    std::optional<std::int64_t> min;
    std::optional<std::int64_t> max;
    bool zeroAllowed = false;  // 0 accepted outside [min, max] (extras.zero_allowed)
    std::uint32_t size = 0;    // bytes: exact length
    std::string_view enumName; // enums: the yml enum name
    std::span<const EnumValue> enumValues;
    bool nfcReadable = true; // readable / writable over NFC owner channel 0x01
    bool nfcWritable = true;
    bool vendorReadable = true; // over the vendor channel 0x02
    bool vendorWritable = true;
    // LoRaWAN key material (lrw_nwkkey, radio_appkey, lrw_nwkskey, lrw_appskey): hidden in MCP
    // output (ADR-0347) and by `hwio sticker config get` unless asked (ADR-0470).
    bool secret = false;
    std::string_view help; // the yml help text (English, CLI / MCP)
};

[[nodiscard]] std::span<const Setting> settings() noexcept;

// "lorawan.lrw_region", "lrw_region" (unique names), case-sensitive. nullptr when unknown.
[[nodiscard]] const Setting* findSetting(std::string_view key) noexcept;
[[nodiscard]] const Setting* findSetting(proto::ConfigGroup group, std::uint32_t field) noexcept;
// "lorawan.lrw_region"; "root.secret_key" for the root fields.
[[nodiscard]] std::string settingKey(const Setting& setting);

// ADR-0469: a setting that belongs to one STICKER and is never written to many at once - the
// LoRaWAN identity (lorawan.radio_deveui, lorawan.lrw_joineui, lorawan.lrw_devaddr) and the four
// LoRaWAN keys (Setting::secret: lrw_nwkkey, radio_appkey, lrw_nwkskey, lrw_appskey). A batch
// selection (GUI Batch tool, `hwio sticker batch change`) never contains one; a template or file
// used for a batch leaves them out and names them.
[[nodiscard]] bool isPerDeviceSetting(const Setting& setting) noexcept;

// ADR-0347, ADR-0470: what MCP replies and `hwio sticker config get` (without --with-keys) show
// instead of a LoRaWAN key (Setting::secret). Never a key: refused as the value of a key by
// parseSettingValue and by the config file readers (refuseHiddenKey).
inline constexpr std::string_view hiddenKeyMarker = "<redacted>";
// The value as shown where the LoRaWAN keys are hidden: hiddenKeyMarker for a Setting::secret
// unless `withKeys`, else formatSettingValue.
[[nodiscard]] std::string shownSettingValue(const Setting& setting, const proto::FieldValue& value,
                                            bool withKeys);
// ADR-0470: usage.invalid_argument (the setting in the message, never the text) when `text`
// (white space around it ignored) is hiddenKeyMarker given as the value of a LoRaWAN key.
[[nodiscard]] Status refuseHiddenKey(const Setting& setting, std::string_view text);

// Parses a value as the CLI, templates and config files write it: bool
// true/false/1/0/yes/no/on/off; integers decimal (or 0x hex); enums by name or shell spelling
// (case-insensitive) or number; bytes as hex (spaces, ':' and '-' allowed). Checks the range /
// size. Error: usage.invalid_argument (which setting and why in the message).
[[nodiscard]] Result<proto::FieldValue> parseSettingValue(const Setting& setting,
                                                          std::string_view text);
// Checks a decoded value against the schema (range, enum, size). Error: usage.invalid_argument.
[[nodiscard]] Status validateSettingValue(const Setting& setting, const proto::FieldValue& value);
// "true", "900", "EU868", "0011aabb" (lowercase hex).
[[nodiscard]] std::string formatSettingValue(const Setting& setting,
                                             const proto::FieldValue& value);

} // namespace hwio::sticker
