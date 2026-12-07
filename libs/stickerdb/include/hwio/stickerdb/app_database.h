#pragma once

// The database of saved STICKERs of an application process (plan 0068 phase C, ADR-0463,
// ADR-0464, ADR-0468): where the GUI, the CLI and `hwio mcp` keep it and how its master key is
// protected. Target hwio_stickerdb_app (links the QtKeychain adapter; only the apps link it, and
// the guard test hwio_stickerdb_app_tests).
//
// Release builds: `<AppData>/stickers` (QStandardPaths::AppDataLocation) with the OS keychain
// (createSystemKeychain()). If the adapter cannot be created, the database is not opened at all
// (that error for every database request): a database is never created with the key file just
// because the keychain adapter failed.
//
// Test builds only (HWIO_TEST_OVERRIDES, ADR-0127, D18):
//   $HWIO_STICKER_TEST_DB=DIR    the database folder, with a FakeKeychain that reports "no keychain
//                                here" (the master key goes to DIR/master.key, so every process of
//                                one test run shares the database);
//   $HWIO_STICKER_TEST_KEYS=FILE a key CSV is the key provider (sticker::KeyStore); without
//                                $HWIO_STICKER_TEST_DB such a run has no database at all.
//   With neither variable and QStandardPaths' test mode on (every test main of this project) the
//   process has no database (stickerdb.unavailable): a test never opens the user's folder or the
//   OS keychain. The end-to-end tests that start `hwio` set $HWIO_STICKER_TEST_DB always
//   (app/cli/tests/cli_process.h).

#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"

#include <filesystem>

namespace hwio::stickerdb {

// The options of the process's StickerDatabaseHost as described above.
[[nodiscard]] StickerDatabaseHost::Options
appDatabaseOptions(Retention retention = Retention::Days90);

// `<AppData>/stickers` (also in test builds; never opened by tests): the folder the diagnostics
// report leaves out.
[[nodiscard]] std::filesystem::path userDatabaseDirectory();

} // namespace hwio::stickerdb
