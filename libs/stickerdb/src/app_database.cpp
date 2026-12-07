#include "hwio/stickerdb/app_database.h"

#include "hwio/core/result.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/system_keychain.h"
#include "hwio/stickerdb/types.h"

#include <QStandardPaths>
#include <QString>

#ifdef HWIO_TEST_OVERRIDES
#include "fake/fake_keychain.h"

#include <QtEnvironmentVariables>
#endif

#include <expected>
#include <filesystem>
#include <memory>
#include <utility>

namespace hwio::stickerdb {

std::filesystem::path userDatabaseDirectory() {
    return std::filesystem::path(
               QStandardPaths::writableLocation(QStandardPaths::AppDataLocation).toStdU16String()) /
           "stickers";
}

StickerDatabaseHost::Options appDatabaseOptions(Retention retention) {
    StickerDatabaseHost::Options options;
#ifdef HWIO_TEST_OVERRIDES
    // ADR-0468 (D18): test builds only.
    const QString testKeys = qEnvironmentVariable("HWIO_STICKER_TEST_KEYS");
    const QString testDb = qEnvironmentVariable("HWIO_STICKER_TEST_DB");
    if (!testKeys.isEmpty()) {
        options.testKeyFile = std::filesystem::path(testKeys.toStdU16String());
    }
    if (!testDb.isEmpty()) {
        options.directory = std::filesystem::path(testDb.toStdU16String());
        options.open = [directory = std::filesystem::path(testDb.toStdU16String()),
                        retention]() -> Result<std::unique_ptr<StickerDatabase>> {
            auto store = std::make_shared<FakeKeychainStore>();
            store->setAvailable(false); // the master key goes to DIR/master.key
            StickerDatabase::Options db;
            db.directory = directory;
            db.keychain = std::make_unique<FakeKeychain>(std::move(store));
            db.retention = retention;
            return StickerDatabase::open(std::move(db));
        };
        return options;
    }
    if (!testKeys.isEmpty() || QStandardPaths::isTestModeEnabled()) {
        return options; // no database in this run (open stays null)
    }
#endif
    options.directory = userDatabaseDirectory();
    options.open = [retention]() -> Result<std::unique_ptr<StickerDatabase>> {
        auto keychain = createSystemKeychain();
        if (!keychain) {
            return std::unexpected(std::move(keychain).error());
        }
        StickerDatabase::Options db;
        db.directory = userDatabaseDirectory();
        db.keychain = std::move(*keychain);
        db.retention = retention;
        return StickerDatabase::open(std::move(db));
    };
    return options;
}

} // namespace hwio::stickerdb
