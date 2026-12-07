#pragma once

// StickerDatabaseHost - the one database of saved STICKERs of a process (plan 0068 phase C,
// ADR-0463): GUI, CLI and `hwio mcp` each own exactly one host for their whole lifetime, so there
// is one StickerDatabase (and one database thread, which QtKeychain needs: system_keychain.h)
// per process.
//
// The database is opened lazily, on the host's own thread, by the first request that needs it
// (StickerDatabase::open blocks, and with a new database a keychain job may wait for a system
// prompt): no caller thread ever blocks on it. Every request returns a std::future with the
// result as a value; the GUI polls them (never waits), the CLI waits. An open that failed is
// remembered for the lifetime of the host (no second database, so no second database thread and
// no second master key); every later request that needs the database gets that error, while the
// requests that need no database (the test key file) keep working.
//
// Keys: from the database through DatabaseKeyProvider, or - test builds only, $HWIO_STICKER_TEST_
// KEYS (ADR-0468, D18) - from a key CSV through sticker::KeyStore (loaded again for every request,
// written back by a key change). The key CSV never reaches a release build: `testKeyFile` and
// setTestKeyFile() exist only with HWIO_STICKERDB_TEST_KEYS (a PUBLIC define of hwio_stickerdb in
// builds with tests or test overrides; a packaged build has neither), and the apps pass
// `testKeyFile` only with HWIO_TEST_OVERRIDES (app_database.h).
//
// Threading: every member may be called from any thread. One owned std::jthread runs the requests
// in order from a bounded queue (queueCapacity, full → internal.queue_full). The destructor stops
// the thread after the request being processed; requests still queued get `cancelled`; then the
// database is closed on the host thread.

#include "hwio/core/bounded_queue.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/sticker_database.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace hwio::stickerdb {

// The one-time import of a key file configured before the database existed (plan 0068 D22).
struct KeyFileImport {
    enum class Outcome : std::uint8_t {
        Imported,   // the database was empty: every row of the file was imported
        NotEmpty,   // the database has saved STICKERs already: nothing imported
        Unreadable, // the file is missing, too large or not a key CSV: nothing imported
    };
    Outcome outcome = Outcome::Unreadable;
    std::size_t stickers = 0;   // Imported: the rows imported (new + updated)
    std::optional<Error> error; // Unreadable: why
};

class StickerDatabaseHost {
public:
    static constexpr std::size_t queueCapacity = 64;

    using Opener = std::function<Result<std::unique_ptr<StickerDatabase>>()>;

    struct Options {
        // Opens the database; called once, on the host thread, by the first request that needs
        // it. Null: there is no database in this process (every database request fails with
        // stickerdb.unavailable) - used by test runs that give only a test key file.
        Opener open;
        // The folder `open` opens the database in (StickerDatabase::databaseFile), for the Doctor
        // check that must not create a database that does not exist yet (plan 0068 E2). Empty:
        // unknown, or no database (`open` null).
        std::filesystem::path directory;
#ifdef HWIO_STICKERDB_TEST_KEYS
        // Test builds only (HWIO_STICKER_TEST_KEYS): the keys come from this key CSV instead of
        // the database. Empty: the database.
        std::filesystem::path testKeyFile;
#endif
    };

    // What a request sees on the host thread. Not for use outside the host's requests.
    class Access {
    public:
        // The database, opened on the first call (the error of the open is remembered).
        [[nodiscard]] Result<StickerDatabase*> database();
#ifdef HWIO_STICKERDB_TEST_KEYS
        [[nodiscard]] const std::filesystem::path& testKeyFile() const noexcept {
            return m_testKeyFile;
        }
#endif

    private:
        friend class StickerDatabaseHost;
        explicit Access(Opener open) : m_open(std::move(open)) {}

        Opener m_open;
#ifdef HWIO_STICKERDB_TEST_KEYS
        std::filesystem::path m_testKeyFile;
#endif
        std::optional<Result<std::unique_ptr<StickerDatabase>>> m_opened;
    };

    explicit StickerDatabaseHost(Options options);
    ~StickerDatabaseHost();
    StickerDatabaseHost(const StickerDatabaseHost&) = delete;
    StickerDatabaseHost& operator=(const StickerDatabaseHost&) = delete;
    StickerDatabaseHost(StickerDatabaseHost&&) = delete;
    StickerDatabaseHost& operator=(StickerDatabaseHost&&) = delete;

#ifdef HWIO_STICKERDB_TEST_KEYS
    // Test builds only (the apps call it only with HWIO_TEST_OVERRIDES): from the next request on
    // the keys come from the key CSV `file`; empty: from the database again.
    [[nodiscard]] std::future<Status> setTestKeyFile(std::filesystem::path file);
#endif

    // Options::directory (empty: unknown or no database). Any thread.
    [[nodiscard]] const std::filesystem::path& directory() const noexcept { return m_directory; }

    // ---- keys (IKeyProvider semantics, ADR-0344 ordering) ---------------------------------------
    // nullopt: not saved. Errors: those of StickerDatabase::findKeys and of opening the database;
    // with a test key file sticker.keys_file_invalid and the read errors of KeyStore::load.
    [[nodiscard]] std::future<Result<std::optional<sticker::DeviceKeys>>>
    findKeys(std::uint32_t serial);
    [[nodiscard]] std::future<Status> stageNewSecret(std::uint32_t serial, crypto::SecretKey next);
    [[nodiscard]] std::future<Status> commitNewSecret(std::uint32_t serial);
    [[nodiscard]] std::future<Status> rollbackNewSecret(std::uint32_t serial);

    // ---- records (ADR-0466) ---------------------------------------------------------------------
    [[nodiscard]] std::future<Status>
    recordRead(std::uint32_t serial, sticker::proto::BasicInfo info,
               std::optional<sticker::proto::ConfigValues> config);
    [[nodiscard]] std::future<Status>
    recordResult(std::uint32_t serial, std::string resultId,
                 std::optional<sticker::proto::ConfigValues> written);

    // D22: imports `file` with "use the file's keys" into the database when it has no saved
    // STICKER yet; never changes the file. Post it before any other request of the process (the
    // records of a first read would make the database non-empty). Errors: those of opening the
    // database and of the import (stickerdb.*); an unreadable file is an Outcome, not an error.
    [[nodiscard]] std::future<Result<KeyFileImport>> importKeyFileOnce(std::filesystem::path file);

    // The review of importing the key CSV `file` (Saved STICKERs → Import…): the file (at most
    // maxImportFileSize) is read on the host thread. Errors: io.read_failed (missing, unreadable,
    // too large), those of StickerDatabase::planImport and of opening the database.
    [[nodiscard]] std::future<Result<std::shared_ptr<const ImportPlan>>>
    planImportFile(std::filesystem::path file);

    // Any other database work, on the host thread (`work` must not keep the reference).
    template <class T>
    [[nodiscard]] std::future<Result<T>> run(std::function<Result<T>(StickerDatabase&)> work) {
        return post<T>([work = std::move(work)](Access& access) -> Result<T> {
            Result<StickerDatabase*> database = access.database();
            if (!database) {
                return std::unexpected(std::move(database).error());
            }
            return work(**database);
        });
    }

private:
    // Called with the host's Access, or with nullptr when the host closes before the job ran.
    using Job = std::function<void(Access*)>;

    template <class T>
    [[nodiscard]] std::future<Result<T>> post(std::function<Result<T>(Access&)> work) {
        auto promise = std::make_shared<std::promise<Result<T>>>();
        std::future<Result<T>> future = promise->get_future();
        Status pushed = push([promise, work = std::move(work)](Access* access) {
            if (access == nullptr) {
                promise->set_value(std::unexpected(closedError()));
                return;
            }
            try {
                promise->set_value(work(*access));
            } catch (...) { // ADR-0007: nothing leaves the host thread as an exception
                promise->set_value(std::unexpected(unexpectedError()));
            }
        });
        if (!pushed) {
            promise->set_value(std::unexpected(std::move(pushed).error()));
        }
        return future;
    }

    [[nodiscard]] Status push(Job job);
    [[nodiscard]] static Error closedError();
    [[nodiscard]] static Error unexpectedError();
    void runJobs(const std::stop_token& stop, Access& access);

    std::filesystem::path m_directory; // set before the thread starts, never changed
    BoundedQueue<Job> m_queue{queueCapacity, OverflowPolicy::Reject};
    std::jthread m_thread; // last member: stopped and joined first
};

// The host as a blocking sticker::IKeyProvider (the CLI: its main thread, or a reader worker while
// the main thread waits; never the GUI thread). As DatabaseKeyProvider, find() keeps the error of a
// failed lookup in lastError(); lookup() returns it.
class HostKeyProvider final : public sticker::IKeyProvider {
public:
    explicit HostKeyProvider(StickerDatabaseHost& host) : m_host(&host) {}

    [[nodiscard]] Result<std::optional<sticker::DeviceKeys>> lookup(std::uint32_t serial);
    [[nodiscard]] const std::optional<Error>& lastError() const noexcept { return m_lastError; }

    [[nodiscard]] std::optional<sticker::DeviceKeys> find(std::uint32_t serial) override;
    [[nodiscard]] Status stageNewSecret(std::uint32_t serial,
                                        const crypto::SecretKey& next) override;
    [[nodiscard]] Status commitNewSecret(std::uint32_t serial) override;
    [[nodiscard]] Status rollbackNewSecret(std::uint32_t serial) override;

private:
    StickerDatabaseHost* m_host; // not owned; outlives the provider
    std::optional<Error> m_lastError;
};

// The value of a host or database future; a dropped request is `cancelled` (never an exception).
template <class T> [[nodiscard]] T takeResult(std::future<T> future) {
    try {
        return future.get();
    } catch (const std::future_error&) {
        return std::unexpected(
            makeError(ErrorCode::Cancelled, "the database of saved STICKERs was closed"));
    }
}

} // namespace hwio::stickerdb
