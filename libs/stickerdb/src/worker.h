#pragma once

// Worker - everything StickerDatabase does, executed on its database thread (plan 0068,
// ADR-0463). Created and destroyed on that thread; owns the QSqlDatabase connection (unique
// connection name) and the master key in memory. Not thread-safe by design: only the database
// thread calls it.

#include "change_log.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/keychain.h"
#include "hwio/stickerdb/types.h"
#include "sql.h"
#include "worker_util.h"

#include <QSqlDatabase>
#include <QString>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::stickerdb {

inline constexpr int currentSchemaVersion = 1;

// What importing a key of the file into an existing row would do.
enum class ImportKeyAction : std::uint8_t { None, Add, Same, Conflict };

// One saved STICKER as an export reads it (ciphertexts).
struct ExportRow {
    std::uint32_t serial = 0;
    std::string name;
    std::optional<std::vector<std::byte>> secret;
    std::optional<std::vector<std::byte>> previous;
    std::optional<std::vector<std::byte>> vendor;
};

class Worker {
public:
    struct Config {
        std::filesystem::path directory;
        std::unique_ptr<IKeychain> keychain; // may be null
        std::chrono::milliseconds busyTimeout{5000};
        Retention retention = Retention::Days90;
        std::function<TimePoint()> clock;
    };

    explicit Worker(Config config);
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    Worker(Worker&&) = delete;
    Worker& operator=(Worker&&) = delete;

    [[nodiscard]] Status open();

    [[nodiscard]] Result<DatabaseInfo> info();
    [[nodiscard]] Status checkWritable();
    [[nodiscard]] Result<std::vector<StickerSummary>> list(const ListQuery& query);
    [[nodiscard]] Result<std::optional<StickerSummary>> find(std::uint32_t serial);
    [[nodiscard]] Status add(const NewSticker& sticker);
    [[nodiscard]] Status rename(std::uint32_t serial, std::string_view name);
    [[nodiscard]] Status setTags(std::uint32_t serial, const std::vector<std::string>& tags);
    [[nodiscard]] Result<std::size_t> remove(const std::vector<std::uint32_t>& serials);
    [[nodiscard]] Result<std::vector<LogEntry>> changeLog(std::uint32_t serial);
    [[nodiscard]] Status setRetention(Retention retention);
    [[nodiscard]] Status recordRead(std::uint32_t serial, const sticker::proto::BasicInfo& info,
                                    const std::optional<sticker::proto::ConfigValues>& config);
    [[nodiscard]] Status recordResult(std::uint32_t serial, std::string_view resultId,
                                      const std::optional<sticker::proto::ConfigValues>& written);

    [[nodiscard]] Result<std::optional<sticker::DeviceKeys>> findKeys(std::uint32_t serial);
    [[nodiscard]] Status setKeys(std::uint32_t serial,
                                 const std::optional<crypto::SecretKey>& secretKey,
                                 const std::optional<crypto::SecretKey>& vendorKey);
    [[nodiscard]] Status stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next);
    [[nodiscard]] Status commitNewSecret(std::uint32_t serial);
    [[nodiscard]] Status rollbackNewSecret(std::uint32_t serial);
    [[nodiscard]] Status unlockKeys();
    [[nodiscard]] Status protectWithKeychain();

    [[nodiscard]] Result<std::shared_ptr<const ImportPlan>> planImport(const std::string& text);
    [[nodiscard]] Result<ImportResult> applyImport(const ImportPlan& plan,
                                                   KeyConflictChoice choice);
    [[nodiscard]] Result<ExportResult> exportCsv(const std::filesystem::path& path,
                                                 const ExportOptions& options);

private:
    [[nodiscard]] QSqlDatabase db() const;
    [[nodiscard]] TimePoint now() const;
    [[nodiscard]] std::string databaseFile() const;
    [[nodiscard]] std::string keyFile() const;
    [[nodiscard]] std::string keychainEntry() const;

    [[nodiscard]] Status prepareFiles();
    [[nodiscard]] Status openConnection();
    [[nodiscard]] Status createOrMigrate();
    [[nodiscard]] Status setUpMasterKey();

    [[nodiscard]] Result<std::optional<std::string>> meta(std::string_view key);
    [[nodiscard]] Status setMeta(std::string_view key, std::string_view value);
    [[nodiscard]] Status addKeysChanged(std::uint64_t count);

    // The master key, read on first use (lazy unlock); a failure is remembered (m_lockError).
    [[nodiscard]] Result<const crypto::Aes256Key*> masterKey();
    [[nodiscard]] Error lock(std::string detail);

    // The rows matching `query` (and `serial` when given), sorted by serial, with their tags.
    [[nodiscard]] Result<std::vector<StickerSummary>> select(const ListQuery& query,
                                                             std::optional<std::uint32_t> serial);
    [[nodiscard]] Result<std::size_t> stickerCount();
    [[nodiscard]] Result<bool> exists(std::uint32_t serial);
    // Inserts an empty row (the database bound checked). Errors: usage.invalid_argument (full).
    // Done: the caller checked the bound for all its rows at once (an import).
    enum class BoundCheck : std::uint8_t { Count, Done };
    [[nodiscard]] Status insertRow(std::uint32_t serial, std::string_view name,
                                   BoundCheck check = BoundCheck::Count);
    [[nodiscard]] Result<std::vector<std::string>> tagsOf(std::uint32_t serial);
    [[nodiscard]] Status replaceTags(std::uint32_t serial, const std::vector<std::string>& tags);
    [[nodiscard]] Status storeKey(std::uint32_t serial, std::string_view column,
                                  const crypto::SecretKey* key);
    [[nodiscard]] Result<std::optional<crypto::SecretKey>>
    loadKey(std::uint32_t serial, std::string_view column,
            const std::optional<std::vector<std::byte>>& stored);

    // Appends a change-log entry (ADR-0466) and prunes the log of `serial`. `settings`: the
    // settings read or written (overlaid on the logged state); nullopt: identity only.
    [[nodiscard]] Status appendLog(std::uint32_t serial, std::string_view kind,
                                   const std::optional<changelog::Settings>& settings,
                                   const std::string& firmware,
                                   std::optional<std::uint32_t> configVersion);
    [[nodiscard]] Status pruneLog(std::uint32_t serial);
    // Every entry aged out: one base entry with the accumulated configuration stays.
    [[nodiscard]] Status rebaseWholeLog(std::uint32_t serial, const std::vector<LogEntry>& entries,
                                        const std::vector<std::string>& jsons);
    [[nodiscard]] Status pruneAllLogs();

    // Errors of the key-change path: a failed write is sticker.keys_write_failed (ADR-0344).
    [[nodiscard]] static Error keyWriteError(Error error);

    // ---- master key set-up and move (ADR-0464) ----
    enum class Placed : std::uint8_t { Keychain, NoKeychain, Failed };
    // Writes `key` to the keychain entry and reads it back. Failed: the reason is remembered
    // (lock()).
    [[nodiscard]] Placed placeInKeychain(const crypto::Aes256Key& key);
    // The key of the key file: an existing file is reused, else `fresh` is written. nullopt:
    // locked.
    [[nodiscard]] std::optional<crypto::Aes256Key> keyForFile(crypto::Aes256Key fresh);
    // Records source and check value and commits `tx`.
    [[nodiscard]] Status recordMasterKey(sql::Transaction& tx, crypto::Aes256Key key,
                                         const std::string& source);
    // A new key in the keychain for protectWithKeychain(). Error: stickerdb.key_unavailable.
    [[nodiscard]] Status writeNewKeychainKey(const crypto::Aes256Key& key);
    [[nodiscard]] Status reencryptAll(const crypto::Aes256Key& from, const crypto::Aes256Key& to);
    // Best effort; a failure is logged.
    void forgetKeychainEntry();

    // ---- CSV (worker_csv.cpp) ----
    [[nodiscard]] Result<ImportKeyAction>
    compareImportedKey(std::uint32_t serial, std::string_view column,
                       const std::optional<crypto::SecretKey>& file,
                       const std::optional<std::vector<std::byte>>& stored);
    [[nodiscard]] Result<bool> reviewExistingRow(ImportPlan& plan, ImportRow& row,
                                                 const sticker::DeviceKeys& keys,
                                                 const util::KeyRow& saved);
    [[nodiscard]] Status planImportRow(ImportPlan& plan, std::uint32_t serial, std::size_t line,
                                       sticker::DeviceKeys keys);
    struct ImportOutcome {
        bool changed = false;
        bool keysChanged = false;
    };
    // Error: stickerdb.import_invalid when the new rows would exceed maxStickers.
    [[nodiscard]] Status checkImportBound(const std::vector<sticker::DeviceKeys>& keys);
    [[nodiscard]] Status applyImportRow(const sticker::DeviceKeys& file, KeyConflictChoice choice,
                                        ImportResult& result);
    [[nodiscard]] Result<bool> insertImported(const sticker::DeviceKeys& file);
    [[nodiscard]] Result<bool> mergeImportedSecret(const sticker::DeviceKeys& file,
                                                   const util::KeyRow& saved,
                                                   KeyConflictChoice choice);
    [[nodiscard]] Result<bool> mergeImportedVendor(const sticker::DeviceKeys& file,
                                                   const util::KeyRow& saved,
                                                   KeyConflictChoice choice);
    [[nodiscard]] Result<ImportOutcome> updateImported(const sticker::DeviceKeys& file,
                                                       const util::KeyRow& saved,
                                                       KeyConflictChoice choice);
    struct ExportRows {
        std::vector<ExportRow> rows;
        std::size_t savedSecrets = 0; // in the whole database
        std::size_t savedVendors = 0;
        bool anyPrevious = false; // among the exported rows
        bool anyKey = false;
    };
    [[nodiscard]] Result<ExportRows> loadExportRows(const ExportOptions& options);
    [[nodiscard]] Result<std::vector<std::string>>
    exportCells(const ExportRow& row, const ExportOptions& options, bool previousColumn,
                const std::vector<std::string>& tags);
    [[nodiscard]] Result<std::string>
    exportedKey(std::uint32_t serial, std::string_view column,
                const std::optional<std::vector<std::byte>>& stored);
    [[nodiscard]] Result<std::map<std::uint32_t, std::vector<std::string>>> tagsBySerial();
    [[nodiscard]] static Status writeExportFile(const std::filesystem::path& path,
                                                std::string_view text);
    [[nodiscard]] Status markCompleteKeyBackup();

    Config m_config;
    QString m_connection;
    std::string m_databaseId;
    std::optional<crypto::Aes256Key> m_master;
    std::optional<Error> m_lockError;
};

} // namespace hwio::stickerdb
