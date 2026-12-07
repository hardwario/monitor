#pragma once

// CSV import and export of saved STICKERs in the HARDWARIO Manager's format (plan 0068 "Import /
// export", ADR-0467, ADR-0350). Reading uses the rules of sticker::KeyStore::parse (any column
// order, unknown columns ignored, the first row of a serial wins, a malformed key imports the row
// without that key, an all-zero secret key is dropped, `previous_secret_key` accepted).
//
// Import is two steps: StickerDatabase::planImport() → the review (counts, rows, issues, key
// conflicts) → StickerDatabase::applyImport() with the user's choice, in one transaction.

#include "hwio/sticker/key_store.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hwio::stickerdb {

// What to do with a row whose secret (or vendor) key differs from the saved one (D13): asked once
// per import.
enum class KeyConflictChoice : std::uint8_t {
    UseFileKeys, // the file's key is saved, the replaced secret key is kept as the previous key
    KeepSavedKeys,
};

enum class ImportRowKind : std::uint8_t {
    New,       // the serial is not saved yet
    Updated,   // the name, a key or a tag changes
    Unchanged, // nothing would change
};

struct ImportRow {
    std::uint32_t serial = 0;
    std::size_t line = 0; // 1-based line of the file
    ImportRowKind kind = ImportRowKind::Unchanged;
    std::string name;          // the file's name (empty: the saved one is kept)
    bool hasSecretKey = false; // the file has a valid secret key for it
    bool hasVendorKey = false;
    // The file's secret key differs from the saved one (listed in the review; applied per choice).
    bool secretKeyConflict = false;
    bool vendorKeyConflict = false;
    // The saved row has an unfinished key change: its keys are never replaced by an import.
    bool keyChangeNotFinished = false;
};

struct ImportIssue {
    std::size_t line = 0;
    std::string reason;   // translated, never containing key text
    bool skipped = false; // true: the row is not imported (bad or duplicate serial)
};

struct ImportCounts {
    std::size_t newRows = 0;
    std::size_t updated = 0;
    std::size_t unchanged = 0;
    std::size_t skipped = 0;
    std::size_t keyConflicts = 0;
};

// The review of an import. Holds the file's keys (zeroised SecretKey); move-only.
class ImportPlan {
public:
    ImportPlan();
    ~ImportPlan();
    ImportPlan(ImportPlan&&) noexcept;
    ImportPlan& operator=(ImportPlan&&) noexcept;
    ImportPlan(const ImportPlan&) = delete;
    ImportPlan& operator=(const ImportPlan&) = delete;

    [[nodiscard]] const ImportCounts& counts() const noexcept { return m_counts; }
    // Valid rows in file order.
    [[nodiscard]] const std::vector<ImportRow>& rows() const noexcept { return m_rows; }
    [[nodiscard]] const std::vector<ImportIssue>& issues() const noexcept { return m_issues; }

private:
    friend class ImportAccess;
    ImportCounts m_counts;
    std::vector<ImportRow> m_rows;
    std::vector<ImportIssue> m_issues;
    std::vector<sticker::DeviceKeys> m_keys; // parallel to m_rows
};

struct ImportResult {
    std::size_t added = 0;
    std::size_t updated = 0;
    std::size_t keysChanged = 0; // rows whose secret or vendor key was added or replaced
};

struct ExportOptions {
    bool withKeys = false;   // secret keys in plain text (and previous keys of unfinished changes)
    bool vendorKeys = false; // only with keys
    bool tags = true;
    // Only these serials (a selection); nullopt: every saved STICKER.
    std::optional<std::vector<std::uint32_t>> serials;
};

struct ExportResult {
    std::size_t rows = 0;
    std::size_t withSecretKey = 0;
    // True when this export contained every saved secret key: the "last export with keys" date was
    // set and the "changed since" counter cleared.
    bool completeKeyBackup = false;
};

} // namespace hwio::stickerdb
