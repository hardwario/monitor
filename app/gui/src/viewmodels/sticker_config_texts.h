#pragma once

// Translated texts of the STICKER Configuration page and the alarm wizard
// (plan/features/0042-sticker-nfc-gui-core.md step 5): setting labels and units, enum value
// names, sensor-type and channel labels of the registry, alarm conditions. The schema's help
// texts, enum names and the registry's labels are English only (CLI / MCP); the GUI shows these
// instead. Context "hwio::gui::StickerConfigTexts". An unknown name falls back to the schema /
// registry spelling.

#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/history.h"

#include <QString>

#include <cstdint>
#include <string_view>

namespace hwio::gui::sticker_config_texts {

// "Report interval" for "interval_report".
[[nodiscard]] QString settingLabel(const sticker::Setting& setting);
// "s", "h", "mV", "" (no unit).
[[nodiscard]] QString settingUnit(const sticker::Setting& setting);
// "Off" for OFF, "EU868" for EU868.
[[nodiscard]] QString enumValueText(const sticker::EnumValue& value);
// "None", "DS18B20 thermometer", "Machine probe", "Type 7" (unknown).
[[nodiscard]] QString sensorTypeText(std::uint32_t typeId);
// "Temperature (SHT4x)" (translated label of the registry channel).
[[nodiscard]] QString channelText(const sticker::formats::SensorTypeInfo& type,
                                  const sticker::formats::SensorChannelInfo& channel);
// "Built-in sensors", "1-Wire slot 2 · DS18B20 thermometer".
[[nodiscard]] QString slotText(std::uint32_t slot, std::uint32_t typeId);
// "°C", "%", "" (registry unit symbols).
[[nodiscard]] QString unitText(std::string_view registryUnit);
// "threshold (analog band)", ...
[[nodiscard]] QString kindText(sticker::formats::ChannelKind kind);
// State trigger of (from, to), momentary-aware ("Rising edge (0 → 1)", "On each event").
[[nodiscard]] QString stateModeText(std::uint8_t from, std::uint8_t to, bool momentary);
// "12", "21.5" (float32 noise trimmed).
[[nodiscard]] QString numberText(float value);
// "Built-in sensors · Temperature (SHT4x)" and "10–30 °C" / "Rising edge (0 → 1)" / "≥ 5 within
// 60 s" of a rule (the channel under the type the rule was written for).
[[nodiscard]] QString alarmTargetText(const sticker::formats::AlarmRule& rule);
[[nodiscard]] QString alarmConditionText(const sticker::formats::AlarmRule& rule);

} // namespace hwio::gui::sticker_config_texts
