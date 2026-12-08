#pragma once

// Configuration files compatible with the HARDWARIO Manager app (plan 0041 step 8, ADR-0350):
// the config export (config_export.dart: one device or a batch), the config CSV (config_csv.dart)
// and "Configure from file" (config_file.dart / config_file_importer.dart).
//
// Export JSON envelope:
//   {"format": "com.hardwario.sticker.config-export", "schema": 1, "exported_at": ISO,
//    "devices": [{"serial", "name"?, "firmware"?, "build"?, "config_version"?,
//                 "config": <proto3 JSON, LoRaWAN keys stripped>}]}
// When only the LoRaWAN section is exported, the file is the flat LoRaWAN keys shape instead
// (lorawanKeysMap; one object, or an array for several devices), keys included, as the Manager.
//
// Reading accepts: the envelope (Monitor addition: the Manager reads only the forms below), a
// JSON list of {"serial", "config"} (batch), {"config": {...}} and a raw proto3-JSON config
// (single), and the config CSV. Every config is migrated to firmware v2.0.0 (config_migration.h)
// and its notes returned. Manager change logs ({"serial", "entries"}) and saved-STICKER lists are
// refused with a message saying so.

#include "hwio/core/result.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/proto/messages.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::sticker::formats {

inline constexpr std::string_view configExportFormat = "com.hardwario.sticker.config-export";
inline constexpr int configExportSchema = 1;
// Bounds of a config file (the Manager's kMaxImportBytes) and of its devices.
inline constexpr std::size_t maxConfigFileSize = std::size_t{2} * 1024 * 1024;
inline constexpr std::size_t maxConfigFileDevices = 10'000;

// The sections a batch export can include (P2P is exported whenever present, as the Manager).
enum class ExportSection : std::uint8_t { Lorawan, Application, Sensors, Alarms };
[[nodiscard]] std::set<ExportSection> allExportSections();

struct DeviceConfig {
    std::uint32_t serial = 0;
    std::optional<std::string> name;
    std::optional<std::string> firmware; // "2.0.0"
    std::optional<std::string> build;    // "main", "dev", "custom"
    std::optional<std::uint32_t> configVersion;
    proto::ConfigValues config;
};

// ADR-0470: whether a config export carries the four LoRaWAN keys (Setting::secret). Only
// `hwio sticker config get --out FILE` asks for them; every other export (the GUI's, a batch's)
// is without them, as the Manager's.
enum class ExportKeys : std::uint8_t { Without, With };

[[nodiscard]] std::string
buildConfigExportJson(std::span<const DeviceConfig> devices, std::string_view exportedAtIso,
                      const std::set<ExportSection>& sections = allExportSections(),
                      ExportKeys keys = ExportKeys::Without);
// One row per device: serial, name, firmware, build, config_version, then `lorawan.<field>`,
// `application.<field>`, `sensors.<field>` of the chosen sections (proto3 JSON names, field
// order; the LoRaWAN keys only with ExportKeys::With, upper-case hex), then an `alarms` column
// holding the alarms group as proto3 JSON. Rectangular; an unset field is blank. CRLF.
[[nodiscard]] std::string buildConfigExportCsv(std::span<const DeviceConfig> devices,
                                               const std::set<ExportSection>& sections,
                                               ExportKeys keys = ExportKeys::Without);
// "sticker-<serial>-<yyyymmdd-hhmm>.<ext>" for one device, "stickers-<n>-<stamp>.<ext>" for
// several (UTC).
[[nodiscard]] std::string configExportFilename(std::span<const DeviceConfig> devices,
                                               std::chrono::system_clock::time_point time,
                                               std::string_view extension = "json");

struct ImportedConfig {
    std::optional<std::uint32_t> serial;
    std::optional<std::string> name;
    proto::ConfigValues config;
    std::vector<ConfigNote> notes; // what the migration changed or dropped
};

struct ConfigFile {
    bool batch = false; // several devices: the caller lets the user pick one
    std::vector<ImportedConfig> devices;
};

// Errors: usage.invalid_argument (not JSON, not a configuration, a change log or saved-STICKER
// list, an invalid value; the device / line in the message).
[[nodiscard]] Result<ConfigFile> parseConfigJson(std::string_view text);
[[nodiscard]] Result<ConfigFile> parseConfigCsv(std::string_view text);
// By extension (.csv, else JSON). Errors: io.file_not_found, io.read_failed,
// usage.invalid_argument (larger than maxConfigFileSize, or as the parsers).
[[nodiscard]] Result<ConfigFile> readConfigFile(const std::filesystem::path& path);

} // namespace hwio::sticker::formats
