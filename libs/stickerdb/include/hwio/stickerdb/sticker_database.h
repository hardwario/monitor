#pragma once

// StickerDatabase - the database of saved STICKERs (plan/features/0068, ADR-0463..0467).
//
// File `<directory>/stickers.sqlite` (the apps pass `<AppData>/stickers`; tests a temporary
// folder), created with user-only permissions (Unix 0600 before SQLite opens it, so the -wal and
// -shm files get the same mode; the folder 0700; Windows: the ACL of the per-user folder, as
// hwio::restrictToOwner), WAL, synchronous=FULL, busy_timeout (5 s), foreign keys on. Forward-only
// migrations by meta.schema_version; a newer schema than this binary knows is
// `stickerdb.unavailable` ("Update HARDWARIO Monitor"). A damaged file is reported, never
// recreated or overwritten.
//
// Threading (ADR-0463): one owned std::jthread owns the QSqlDatabase connection and calls the
// IKeychain; no Qt SQL object crosses a thread. Requests go through a bounded queue
// (queueCapacity; full → internal.queue_full); every request returns a std::future with the
// result as a value. Every write is one `BEGIN IMMEDIATE` transaction; a write that cannot get
// the lock within the busy timeout is `stickerdb.busy`. Several processes (GUI, CLI, `hwio mcp`)
// may open the same file at once.
//
// Keys (ADR-0464): stored as nonce(12) ‖ AES-256-GCM ‖ tag(16) with AAD = database id ‖ serial
// ‖ column, under one random 32-byte master key. Its source (meta.key_source) is chosen once,
// when the first master key is set up: normally when the database is created, again at the next
// open / key operation only while no key source is recorded (the keychain refused it). The
// keychain; the key file `<directory>/master.key` only when the keychain reports that there is
// none (KeychainFailure::NoBackend, or no IKeychain given).
// A database never gets a second master key: an unreadable entry or a wrong check value is
// `stickerdb.key_unavailable` for the key functions, while every keyless function keeps working.
// The master key is read on the first function that needs a key (no keychain prompt for a
// listing); a failure is remembered until unlockKeys().
//
// Errors of every function: stickerdb.unavailable (the file cannot be read or written; the reason
// in `detail`), stickerdb.busy, internal.queue_full, cancelled (the database is closing).

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/keychain.h"
#include "hwio/stickerdb/types.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hwio::stickerdb {

class Worker;

class StickerDatabase {
public:
    static constexpr std::size_t queueCapacity = 64;
    static constexpr std::chrono::milliseconds defaultBusyTimeout{5000};

    struct Options {
        std::filesystem::path directory;
        // The OS keychain (QtKeychainAdapter) or a FakeKeychain; nullptr: no keychain in this
        // process (a new database then gets the key file).
        std::unique_ptr<IKeychain> keychain;
        std::chrono::milliseconds busyTimeout = defaultBusyTimeout;
        Retention retention = Retention::Days90;
        // Wall clock (tests); default Clock::now.
        std::function<TimePoint()> clock;
    };

    // Starts the database thread, creates the folder / file / schema when missing, migrates, and
    // (only for a new database) sets up the master key. Blocks until that is done. Errors:
    // stickerdb.unavailable, stickerdb.busy, usage.invalid_argument (empty directory).
    [[nodiscard]] static Result<std::unique_ptr<StickerDatabase>> open(Options options);

    // Stops the thread after the request being processed (requests not started get `cancelled`
    // through a broken promise) and joins it.
    ~StickerDatabase();
    StickerDatabase(const StickerDatabase&) = delete;
    StickerDatabase& operator=(const StickerDatabase&) = delete;
    StickerDatabase(StickerDatabase&&) = delete;
    StickerDatabase& operator=(StickerDatabase&&) = delete;

    [[nodiscard]] const std::filesystem::path& directory() const noexcept;
    // `<directory>/stickers.sqlite`, `<directory>/master.key`.
    [[nodiscard]] static std::filesystem::path databaseFile(const std::filesystem::path& directory);
    [[nodiscard]] static std::filesystem::path keyFile(const std::filesystem::path& directory);

    // ---- keyless -------------------------------------------------------------------------------
    [[nodiscard]] std::future<Result<DatabaseInfo>> info();
    // Doctor (plan 0068 E2): takes the write lock (BEGIN IMMEDIATE) and changes one row in a
    // transaction that is rolled back, so nothing is changed. Errors: stickerdb.unavailable (the
    // file or its folder is read-only), stickerdb.busy.
    [[nodiscard]] std::future<Status> checkWritable();
    // Sorted by serial; at most maxStickers rows.
    [[nodiscard]] std::future<Result<std::vector<StickerSummary>>> list(ListQuery query = {});
    [[nodiscard]] std::future<Result<std::optional<StickerSummary>>> find(std::uint32_t serial);
    // Errors: usage.invalid_argument (serial 0, the serial is saved already, more than
    // maxStickers, a name over maxNameLength, more than maxTagsPerSticker tags).
    [[nodiscard]] std::future<Status> add(NewSticker sticker);
    // An empty name clears it. Errors: sticker.unknown_device, usage.invalid_argument.
    [[nodiscard]] std::future<Status> rename(std::uint32_t serial, std::string name);
    // Replaces the tags (normalised as the Manager does). Errors: sticker.unknown_device,
    // usage.invalid_argument (more than maxTagsPerSticker).
    [[nodiscard]] std::future<Status> setTags(std::uint32_t serial, std::vector<std::string> tags);
    // Deletes the rows with their keys, tags and change log; returns how many existed.
    [[nodiscard]] std::future<Result<std::size_t>> remove(std::vector<std::uint32_t> serials);
    // Oldest first.
    [[nodiscard]] std::future<Result<std::vector<LogEntry>>> changeLog(std::uint32_t serial);
    // Sets the retention and prunes every change log at once.
    [[nodiscard]] std::future<Status> setRetention(Retention retention);

    // ADR-0466: after every successful bootstrap. Creates the row when missing (without a key),
    // sets firmware, configuration version, first / last seen, and appends a change-log entry when
    // the non-secret configuration or the firmware / configuration version differs from the last
    // logged state. Errors: usage.invalid_argument (serial 0, the database is full).
    [[nodiscard]] std::future<Status>
    recordRead(std::uint32_t serial, sticker::proto::BasicInfo info,
               std::optional<sticker::proto::ConfigValues> config);
    // The last batch (or other) result of a STICKER: a stable id such as "written", "unchanged"
    // or an error id ([a-z0-9._-], at most maxResultIdLength). `written` (the settings written)
    // is logged as a "write" entry. Creates the row when missing (D23).
    [[nodiscard]] std::future<Status>
    recordResult(std::uint32_t serial, std::string resultId,
                 std::optional<sticker::proto::ConfigValues> written);

    // ---- keys ----------------------------------------------------------------------------------
    // The keys of `serial` (a sticker::DeviceKeys as KeyStore::find returns it), nullopt when the
    // serial is not saved. A row without any key needs no master key. Errors:
    // stickerdb.key_unavailable, crypto.auth_failed (a stored value does not open: damaged or
    // moved), dependency.crypto_not_found.
    [[nodiscard]] std::future<Result<std::optional<sticker::DeviceKeys>>>
    findKeys(std::uint32_t serial);
    // Add… / "Add its key…": creates the row when missing and sets the given keys (nullopt:
    // unchanged). An all-zero secret key is refused. Errors: stickerdb.key_unavailable,
    // usage.invalid_argument.
    [[nodiscard]] std::future<Status> setKeys(std::uint32_t serial,
                                              std::optional<crypto::SecretKey> secretKey,
                                              std::optional<crypto::SecretKey> vendorKey);
    // ADR-0344 ordering (kept by ADR-0463): before a set_secret_key / vendor_reset command the
    // current secret becomes previous_secret_key and `next` the secret key, committed durably
    // (synchronous=FULL) before this returns. Errors: sticker.unknown_device (no row),
    // usage.invalid_argument (a change is already staged: commit or roll it back first),
    // stickerdb.key_unavailable, stickerdb.busy, sticker.keys_write_failed (the database could
    // not be written; nothing was changed).
    [[nodiscard]] std::future<Status> stageNewSecret(std::uint32_t serial, crypto::SecretKey next);
    // The device answered with the new key: clears previous_secret_key. No-op when nothing is
    // staged. Errors as stageNewSecret.
    [[nodiscard]] std::future<Status> commitNewSecret(std::uint32_t serial);
    // The device still answers with the previous key: it becomes the secret key again. No-op when
    // nothing is staged. Errors as stageNewSecret.
    [[nodiscard]] std::future<Status> rollbackNewSecret(std::uint32_t serial);

    // Forgets a remembered key_unavailable and reads the master key again.
    [[nodiscard]] std::future<Status> unlockKeys();
    // Settings "Protect with the system keychain" (ADR-0464): only for key source `file`. A new
    // master key goes to the keychain and every stored key is re-encrypted with it in one
    // transaction; then master.key is deleted. Errors: usage.invalid_argument (not the file
    // source), stickerdb.key_unavailable (the keychain cannot be written or read back, or the
    // current key cannot be read).
    [[nodiscard]] std::future<Status> protectWithKeychain();

    // ---- CSV (ADR-0467) ------------------------------------------------------------------------
    // The review of importing `text` (at most maxImportFileSize). Errors: stickerdb.import_invalid
    // (not a key CSV at all: the line and reason in the cause), stickerdb.key_unavailable (the file
    // has keys and the master key cannot be read).
    [[nodiscard]] std::future<Result<std::shared_ptr<const ImportPlan>>>
    planImport(std::string text);
    // Applies a plan in one transaction, re-checked against the rows as they are now. Errors:
    // stickerdb.import_invalid (the result would exceed maxStickers), stickerdb.key_unavailable.
    [[nodiscard]] std::future<Result<ImportResult>>
    applyImport(std::shared_ptr<const ImportPlan> plan, KeyConflictChoice choice);
    // Writes `path` (QSaveFile, user-only permissions) with the Manager's headers. Errors:
    // io.write_failed, stickerdb.key_unavailable (with keys).
    [[nodiscard]] std::future<Result<ExportResult>> exportCsv(std::filesystem::path path,
                                                              ExportOptions options);

    struct Shared;
    // Only open() can make one (the tag is private).
    class Private {
        friend class StickerDatabase;
        Private() = default;
    };
    StickerDatabase(Private tag, std::shared_ptr<Shared> shared);

private:
    template <class T> std::future<Result<T>> post(std::function<Result<T>(Worker&)> work);

    std::shared_ptr<Shared> m_shared;
};

} // namespace hwio::stickerdb
