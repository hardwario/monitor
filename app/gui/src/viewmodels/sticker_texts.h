#pragma once

// Texts of STICKER values for the STICKER pages (plan/features/0042-sticker-nfc-gui-core.md, Info
// and Commands): translated labels of the device status flags, the telemetry of `sample` and the
// radio state, with the scaling of the firmware's Telemetry message as the Manager app renders it
// (sticker_command_views.dart: voltage ×50 V, temperature ×100 °C, humidity ×2 %RH, pressure ×10
// hPa, altitude ×10 m, illuminance /2 lux, input voltages mV). Rows are QVariantMaps
// {label, value} for QML; labels are in the "hwio::gui::StickerTexts" context.

#include "hwio/sticker/proto/messages.h"

#include <QString>
#include <QVariantList>

#include <cstdint>
#include <span>

namespace hwio::gui::sticker_texts {

// [{id ("alarm", ...), text (translated), warning (bool)}] of the set bits of Info.device_status.
[[nodiscard]] QVariantList statusFlags(std::uint32_t status);
// "Device status" flag 17: the claim window is open.
[[nodiscard]] bool claimActive(std::uint32_t status) noexcept;
// [{label, value}] of the fields present in a sample.
[[nodiscard]] QVariantList telemetryRows(const sticker::proto::Telemetry& telemetry);
// [{label, value}] of the fields present in the radio state.
[[nodiscard]] QVariantList radioRows(const sticker::proto::RadioState& state);
// "2.0.0".
[[nodiscard]] QString firmwareText(const sticker::proto::BasicInfo& basic);
// Lowercase hex.
[[nodiscard]] QString hexText(std::span<const std::byte> bytes);
// "3.01 V" from millivolts.
[[nodiscard]] QString voltsText(std::uint32_t millivolts);
// "2 d 3 h", "4 h 12 min", "35 s".
[[nodiscard]] QString durationText(std::uint64_t seconds);
// "2026-12-01 10:00:00 UTC".
[[nodiscard]] QString utcText(std::uint32_t unixTime);

} // namespace hwio::gui::sticker_texts
