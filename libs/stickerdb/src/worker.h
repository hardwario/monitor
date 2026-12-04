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

#include <QSqlDatabase>
#include <QString>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::stickerdb {

inline constexpr int currentSchemaVersion = 1;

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
    [[nodiscard]] Status insertRow(std::uint32_t serial, std::string_view name);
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
    [[nodiscard]] Status pruneAllLogs();

    // Errors of the key-change path: a failed write is sticker.keys_write_failed (ADR-0344).
    [[nodiscard]] static Error keyWriteError(Error error);

    Config m_config;
    QString m_connection;
    std::string m_databaseId;
    std::optional<crypto::Aes256Key> m_master;
    std::optional<Error> m_lockError;
};

} // namespace hwio::stickerdb
