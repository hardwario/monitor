#pragma once

// Change-log values of libs/stickerdb (plan 0068, ADR-0466): a configuration as a flat map of
// non-secret settings ("lorawan.lrw_region" -> "EU868"; keys hwio::sticker::settingKey, values
// formatSettingValue), its JSON form stored in log.changes_json, and the base / diff folding the
// Manager's sticker_log.dart uses. The four LoRaWAN key settings (Setting::secret) and the root
// identity fields (secret key, claim token, vendor token, serial, nonce counter) are never
// included; scrub() removes them (and anything that is not a known setting) again before storing.

#include "hwio/sticker/proto/messages.h"

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hwio::stickerdb::changelog {

using Settings = std::map<std::string, std::string>;

[[nodiscard]] Settings fromConfig(const sticker::proto::ConfigValues& config);
// Keeps only known, on-wire, non-secret settings.
[[nodiscard]] Settings scrub(Settings settings);
[[nodiscard]] std::string toJson(const Settings& settings);
// A flat JSON object of strings; nullopt when the text is not one.
[[nodiscard]] std::optional<Settings> fromJson(std::string_view json);
// Folds the entries (oldest first): each one's settings replace the earlier values.
[[nodiscard]] Settings accumulate(std::span<const std::string> changesJsons);
// The settings of `next` whose value differs from (or is missing in) `current`.
[[nodiscard]] Settings changed(const Settings& current, const Settings& next);

} // namespace hwio::stickerdb::changelog
