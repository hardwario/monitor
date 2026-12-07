#pragma once

// Value types of the database of saved STICKERs (plan/features/0068, ADR-0463..0467). None of
// them holds a key: keys leave the database only as crypto::SecretKey inside sticker::DeviceKeys
// (StickerDatabase::findKeys) or in an export file chosen by the user.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::stickerdb {

using Clock = std::chrono::system_clock;
using TimePoint = Clock::time_point;

// Bounds (plan 0068 "Database").
inline constexpr std::size_t maxStickers = 100'000;
inline constexpr std::size_t maxTagsPerSticker = 32;
inline constexpr std::size_t maxTagLength = 32;   // characters (UTF-16 code units, as the Manager)
inline constexpr std::size_t maxNameLength = 256; // bytes of UTF-8 (own bound of a name)
inline constexpr std::size_t maxLogEntriesPerSticker = 200;
inline constexpr std::size_t maxChangesJsonSize = std::size_t{16} * 1024;
inline constexpr std::size_t maxImportFileSize = std::size_t{16} * 1024 * 1024;
inline constexpr std::size_t maxResultIdLength = 64;

// Where the master key is kept (meta.key_source, ADR-0464).
enum class KeySource : std::uint8_t {
    None,     // not set up yet (no key could be stored so far)
    Keychain, // OS keychain entry "sticker-db/<database id>" of service com.hardwario.monitor
    File,     // <directory>/master.key (user-only permissions): "less protected"
};

// Whether the stored keys can be used in this process.
enum class KeyAccess : std::uint8_t {
    NotTried, // the master key is read on the first operation that needs a key
    Unlocked,
    Locked, // stickerdb.key_unavailable (keyless functions still work)
};

// Key state of one STICKER as the Saved STICKERs table shows it.
enum class KeyState : std::uint8_t {
    NoKey,
    KeySaved,
    KeyChangeNotFinished, // a previous secret key is kept (ADR-0344 ordering)
};

// Change-log retention (Settings → STICKER). Off keeps entries regardless of age (as the
// Manager's retention 0); the 200-entry bound applies always.
enum class Retention : std::uint8_t { Off, Days30, Days60, Days90 };

// The retention setting of the shared settings file, read by the GUI (Settings → STICKER) and the
// CLI when they open the database (plan 0068 phase D, step E1 follow-up): days, 0 = Off, 30, 60,
// 90; any other value is the default.
inline constexpr std::string_view retentionSettingKey = "sticker/logRetentionDays";
inline constexpr int defaultRetentionDays = 90;
[[nodiscard]] constexpr Retention retentionFromDays(int days) noexcept {
    switch (days) {
    case 0:
        return Retention::Off;
    case 30:
        return Retention::Days30;
    case 60:
        return Retention::Days60;
    default:
        return Retention::Days90;
    }
}

struct StickerSummary {
    std::uint32_t serial = 0;
    std::string name;
    std::vector<std::string> tags; // normalised, sorted case-insensitively
    std::string firmware;          // "2.0.1", empty when never read
    std::optional<std::uint32_t> configVersion;
    std::optional<TimePoint> firstSeen;
    std::optional<TimePoint> lastSeen;
    std::string lastResult; // stable id given by the caller of recordResult(), empty if none
    std::optional<TimePoint> lastResultAt;
    KeyState keyState = KeyState::NoKey;
    bool hasVendorKey = false;
};

struct ListQuery {
    // Case-insensitive substring of the name, the decimal serial or a tag; empty: all.
    std::string text;
    // Only STICKERs with this tag (case-insensitive); empty: any.
    std::string tag;
};

struct DatabaseInfo {
    std::string databaseId; // random UUID of this database (not secret)
    int schemaVersion = 0;
    std::size_t stickers = 0;
    std::size_t withKey = 0;
    KeySource keySource = KeySource::None;
    KeyAccess keyAccess = KeyAccess::NotTried;
    std::optional<TimePoint> lastExportWithKeys;
    std::uint64_t keysChangedSinceExport = 0;
};

// D12 (ADR-0467): remind the user to export the keys - some keys are saved and there was no export
// with keys yet, or keys were added or changed since. Settings → STICKER and Doctor use this rule.
[[nodiscard]] inline bool exportReminderDue(const DatabaseInfo& info) noexcept {
    return info.withKey > 0 && (!info.lastExportWithKeys || info.keysChangedSinceExport > 0);
}

// One change-log entry (ADR-0466). `changesJson` is a JSON object of non-secret settings
// ("lorawan.lrw_region": "EU868", keys as hwio::sticker::settingKey, values as
// formatSettingValue): the full configuration known at that time when `base` is true, otherwise
// only the settings that changed. "{}" for an entry that records only firmware / configuration
// version. LoRaWAN key fields, claim and vendor tokens never appear.
struct LogEntry {
    std::int64_t id = 0;
    TimePoint at;
    std::string kind; // "read" or "write"
    bool base = false;
    std::string changesJson;
    std::string firmware;
    std::optional<std::uint32_t> configVersion;
};

// A new saved STICKER (Add…). Keys are given separately (StickerDatabase::setKeys).
struct NewSticker {
    std::uint32_t serial = 0;
    std::string name;
    std::vector<std::string> tags;
};

} // namespace hwio::stickerdb
