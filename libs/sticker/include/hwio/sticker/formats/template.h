#pragma once

// Configuration templates compatible with the HARDWARIO Manager app (plan 0041 step 8,
// ADR-0350): a named, reusable subset of a STICKER configuration (config_template.dart), its
// share hex string (template_share_codec.dart; QR codes are replaced by copy/paste) and the
// template folder (TemplateStore).
//
// A template holds only the curated fields of its sections, so it never carries a secret key, a
// vendor token, a LoRaWAN key, an EUI or a 1-Wire ROM:
//   lorawanBasics: lorawan region, sub_band, network, activation (1, 2, 3, 5)
//   interval:      application interval_sample, interval_report (2, 3)
//   history:       application history_enable, history_channels (4, 9)
//   sensors:       sensors 1, 2, 5, 6, 8, 9, 10, 15..18, 22, 27..29 (no ROMs 11..14, types 23..26)
//   alarms:        alarms alarm_limit, alarm_0..15, alarm_buzzer_mode, radio_alarm_ack
// Every template read (JSON record, hex, file) is re-curated through these sections.
//
// Template file = the Manager's stored record:
//   {"name", "payload_b64" (base64 of the serialized partial AppConfigMessage), "created_at",
//    "source_serial"?, "schema": 2, "migration_notes"?: ["gpioConverted", ...]}
// Records of schema 1 are migrated on load (config_migration.h); keys such as "secret_key" or
// "vendor_key" in a record are ignored and never written.

#include "hwio/core/result.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/proto/messages.h"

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

// Declaration order is the display order (as the Manager's configuration screen).
enum class TemplateSection : std::uint8_t { LorawanBasics, Interval, Sensors, History, Alarms };

[[nodiscard]] std::set<TemplateSection> allTemplateSections();
[[nodiscard]] proto::ConfigGroup templateSectionGroup(TemplateSection section) noexcept;
[[nodiscard]] std::span<const std::uint32_t>
templateSectionFields(TemplateSection section) noexcept;

// The sections `config` provides: those with at least one of their fields set.
[[nodiscard]] std::set<TemplateSection> templateSections(const proto::ConfigValues& config);
// Only the fields of `sections` that are set in `source` (buildTemplatePayload).
[[nodiscard]] proto::ConfigValues curateTemplate(const proto::ConfigValues& source,
                                                 const std::set<TemplateSection>& sections);

inline constexpr int configTemplateSchema = 2;
inline constexpr std::size_t maxTemplateNameLength = 100; // characters
inline constexpr std::size_t maxTemplateHexLength = 8192; // Manager _kMaxTemplateHexChars

struct ConfigTemplate {
    std::string name;
    proto::ConfigValues config; // curated
    std::string createdAtIso;
    std::optional<std::uint32_t> sourceSerial;
    std::vector<ConfigNote> migrationNotes; // shown until the user has seen them
    friend bool operator==(const ConfigTemplate&, const ConfigTemplate&) = default;
};

// The Manager store record (see above), pretty-printed.
[[nodiscard]] std::string templateToJson(const ConfigTemplate& t);
// Errors: usage.invalid_argument (not a template record, a bad payload, an empty name).
[[nodiscard]] Result<ConfigTemplate> templateFromJson(std::string_view text);

// The payload as upper-case hex, for sharing.
[[nodiscard]] std::string templateToHex(const ConfigTemplate& t);
// A shared hex string (case-insensitive, spaces allowed): migrated, then re-curated. Errors:
// usage.invalid_argument (longer than maxTemplateHexLength, not hex, not a configuration, no
// template field).
[[nodiscard]] Result<ConfigTemplate> templateFromHex(std::string_view hex, std::string name,
                                                     std::string createdAtIso);

// Templates as one JSON file each in a folder (ADR-0350; default <AppData>/templates, chosen by
// the caller). File names come from the template name (characters other than letters, digits,
// space, '-', '_' and '.' become '_'; "-2", "-3"... on a clash); the name inside the file is the
// identity (exact match). Bounded: maxTemplates files, maxTemplateFileSize bytes each. Not
// thread-safe: one owner.
class TemplateStore {
public:
    static constexpr std::size_t maxTemplates = 1000;
    static constexpr std::size_t maxTemplateFileSize = std::size_t{64} * 1024;

    explicit TemplateStore(std::filesystem::path directory);

    [[nodiscard]] const std::filesystem::path& directory() const noexcept { return m_directory; }

    struct Listing {
        std::vector<ConfigTemplate> templates;      // sorted by name, case-insensitively
        std::vector<std::filesystem::path> skipped; // files that are not readable templates
    };
    // A missing folder is an empty list. Errors: io.read_failed (the folder cannot be read).
    [[nodiscard]] Result<Listing> list() const;
    // nullopt when there is no template of that name.
    [[nodiscard]] Result<std::optional<ConfigTemplate>> load(std::string_view name) const;
    // Adds or replaces (by name) the template; creates the folder. Errors: usage.invalid_argument
    // (an empty or too long name, a file over maxTemplateFileSize, maxTemplates reached),
    // io.write_failed.
    [[nodiscard]] Status save(const ConfigTemplate& t);
    // Deletes the template's file (nothing when absent). Error: io.write_failed.
    [[nodiscard]] Status remove(std::string_view name);
    // Reads a template file (as templateToJson writes it) and saves it into the folder.
    [[nodiscard]] Result<ConfigTemplate> importFile(const std::filesystem::path& file);
    // Writes the template of `name` to `file`. Errors: io.file_not_found (no such template),
    // io.write_failed.
    [[nodiscard]] Status exportFile(std::string_view name, const std::filesystem::path& file) const;

private:
    struct Entry {
        std::filesystem::path file;
        ConfigTemplate t;
    };
    [[nodiscard]] Result<std::vector<Entry>>
    entries(std::vector<std::filesystem::path>* skipped) const;

    std::filesystem::path m_directory;
};

// Reads a template file (≤ TemplateStore::maxTemplateFileSize). Errors: io.*,
// usage.invalid_argument.
[[nodiscard]] Result<ConfigTemplate> readTemplateFile(const std::filesystem::path& file);

} // namespace hwio::sticker::formats
