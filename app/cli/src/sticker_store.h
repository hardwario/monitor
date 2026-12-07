#pragma once

// The database of saved STICKERs of one `hwio` process (plan 0068 phase C, ADR-0463, ADR-0468):
// owned by main() for the whole run and reached through Context::stickers. The
// StickerDatabaseHost is created by the first command that uses a STICKER and opens the database
// on its own thread (stickerdb::appDatabaseOptions: `<AppData>/stickers` with the OS keychain;
// test builds: $HWIO_STICKER_TEST_DB / $HWIO_STICKER_TEST_KEYS). There is no key-file option:
// keys get in with `hwio sticker db import`.
//
// At the creation of the host, before any other request:
// - D22: a key file still configured in Monitor's settings (`sticker/keysFile`, the GUI's former
//   setting) is imported once into an empty database with "use the file's keys"; one line on
//   stderr says what happened; the setting is removed unless the database could not be opened;
// - $HWIO_STICKER_KEYS, if set, is no longer read: one line on stderr says how to import it.
//
// Records (recordRead, recordResult) are posted without waiting; the destructor waits for them,
// so the database thread is not closed before they are written. A failed record is logged, never
// an error of the command.
//
// Threading: the CLI's main thread (commands, `hwio mcp`'s event loop); the host itself is
// thread-safe.

#include "hwio/core/result.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"

#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <vector>

namespace hwio::cli {

class StickerStore {
public:
    // Records waited for at once when more are pending (a long batch run).
    static constexpr std::size_t maxPendingRecords = 64;

    // `options` makes the host's options (main(): stickerdb::appDatabaseOptions; hwio_cli_impl
    // itself never links the OS keychain adapter). Null: no database in this process.
    explicit StickerStore(std::function<stickerdb::StickerDatabaseHost::Options()> options);
    ~StickerStore();
    StickerStore(const StickerStore&) = delete;
    StickerStore& operator=(const StickerStore&) = delete;
    StickerStore(StickerStore&&) = delete;
    StickerStore& operator=(StickerStore&&) = delete;

    // The change-log retention of the shared settings file (stickerdb::retentionSettingKey, the
    // GUI's Settings → STICKER), the default when it cannot be read: main() passes it to
    // stickerdb::appDatabaseOptions so the CLI prunes the change log as the GUI does.
    [[nodiscard]] static stickerdb::Retention userRetention();

    // The host, created on the first call (with the one-time notices above).
    [[nodiscard]] stickerdb::StickerDatabaseHost& host();
    // The same host for `hwio doctor` / `hwio diag report` (plan 0068 E2): created without the
    // one-time notices and the D22 import (a check never imports or creates anything); a later
    // host() still runs them once. Shared with the checks' context (EnvironmentContext::stickers).
    [[nodiscard]] std::shared_ptr<stickerdb::StickerDatabaseHost> sharedHost();
    // Keeps a record's future; it is waited for before the process ends.
    void keep(std::future<Status> record);
    // Waits for every kept record (logging failures).
    void flush();

private:
    void migrateKeyFile();

    std::function<stickerdb::StickerDatabaseHost::Options()> m_options;
    std::shared_ptr<stickerdb::StickerDatabaseHost> m_host; // shared with the Doctor checks only
    bool m_migrated = false;                                // host() ran the one-time notices
    std::vector<std::future<Status>> m_records;             // at most maxPendingRecords
};

} // namespace hwio::cli
