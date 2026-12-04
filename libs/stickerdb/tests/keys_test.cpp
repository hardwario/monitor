// Keys of the database of saved STICKERs (plan 0068 step B3 and the key API, ADR-0464, ADR-0344):
// the master key source (keychain; key file only for a database created without a keychain),
// never a second master key, the check value, keyless functions while locked, "move file →
// keychain", the AAD binding (rows, columns, databases), stage / commit / rollback and a crash
// between stage and commit. Every test uses FakeKeychain.

#include "hwio/core/error.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"
#include "test_support.h"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifndef HWIO_STICKERDB_CHILD
#error "HWIO_STICKERDB_CHILD must be defined (libs/stickerdb/tests/CMakeLists.txt)"
#endif

namespace hwio::stickerdb::test {
namespace {

namespace fs = std::filesystem;

class KeysTest : public DatabaseTest {
protected:
    std::string entry(StickerDatabase& db) { return "sticker-db/" + get(db.info())->databaseId; }

    static void saveKeys(StickerDatabase& db, std::uint32_t serial, std::string_view secret,
                         std::optional<std::string_view> vendor = std::nullopt) {
        std::optional<crypto::SecretKey> vendorKey;
        if (vendor) {
            vendorKey = keyOf(*vendor);
        }
        auto saved = get(db.setKeys(serial, keyOf(secret), std::move(vendorKey)));
        ASSERT_TRUE(saved) << saved.error().detail;
    }

    static std::optional<sticker::DeviceKeys> keysOf(StickerDatabase& db, std::uint32_t serial) {
        auto keys = get(db.findKeys(serial));
        EXPECT_TRUE(keys) << (keys ? "" : keys.error().detail);
        return keys ? std::move(*keys) : std::nullopt;
    }
};

TEST_F(KeysTest, NewDatabaseKeepsTheMasterKeyInTheKeychain) {
    auto db = openOk();
    const auto info = get(db->info()).value();
    EXPECT_EQ(info.keySource, KeySource::Keychain);
    EXPECT_EQ(info.keyAccess, KeyAccess::Unlocked);
    EXPECT_TRUE(store->contains(entry(*db)));
    EXPECT_EQ(store->size(), 1U);
    EXPECT_FALSE(fs::exists(StickerDatabase::keyFile(dir())));
    saveKeys(*db, 1, keyA, keyB);
    const auto keys = keysOf(*db, 1);
    ASSERT_TRUE(keys);
    EXPECT_EQ(hexOf(keys->secretKey), keyA);
    EXPECT_EQ(hexOf(keys->vendorKey), keyB);
    EXPECT_FALSE(keys->previousSecretKey);
    // The key never lands in the file as text.
    EXPECT_EQ(readFile(file()).indexOf(QByteArray::fromHex(QByteArray(keyA.data()))), -1);
}

TEST_F(KeysTest, ReopenReadsTheKeychainOnlyWhenAKeyIsNeeded) {
    {
        auto db = openOk();
        saveKeys(*db, 1, keyA);
        HWIO_ASSERT_OK(get(db->add(newSticker(2))));
    }
    const std::size_t readsBefore = store->reads();
    auto db = openOk();
    HWIO_ASSERT_OK(get(db->list()));
    EXPECT_EQ(get(db->info())->keyAccess, KeyAccess::NotTried);
    EXPECT_EQ(store->reads(), readsBefore);
    // A row without keys needs no master key.
    EXPECT_TRUE(keysOf(*db, 2));
    EXPECT_EQ(store->reads(), readsBefore);
    EXPECT_EQ(hexOf(keysOf(*db, 1)->secretKey), keyA);
    EXPECT_EQ(store->reads(), readsBefore + 1);
}

TEST_F(KeysTest, NoKeychainAtCreationUsesAnOwnerOnlyKeyFile) {
    for (const bool noBackend : {false, true}) {
        SCOPED_TRACE(noBackend ? "keychain without backend" : "no keychain object");
        fs::remove_all(dir());
        store->setAvailable(!noBackend);
        auto db = openOk(noBackend ? Keychain::Fake : Keychain::None);
        ASSERT_TRUE(db);
        EXPECT_EQ(get(db->info())->keySource, KeySource::File);
        const fs::path keyFile = StickerDatabase::keyFile(dir());
        ASSERT_TRUE(fs::exists(keyFile));
#ifndef _WIN32
        EXPECT_EQ(fs::status(keyFile).permissions() & fs::perms::all,
                  fs::perms::owner_read | fs::perms::owner_write);
#endif
        EXPECT_EQ(store->size(), 0U);
        saveKeys(*db, 1, keyA);
        db.reset();
        auto reopened = openOk(Keychain::None);
        EXPECT_EQ(hexOf(keysOf(*reopened, 1)->secretKey), keyA);
    }
}

TEST_F(KeysTest, KeychainUnavailableForAnExistingDatabaseNeverCreatesASecondKey) {
    {
        auto db = openOk();
        saveKeys(*db, 1, keyA);
        HWIO_ASSERT_OK(get(db->add(newSticker(2, "plain"))));
    }
    const std::size_t writesBefore = store->writes();
    store->setAvailable(false); // e.g. an SSH session
    auto db = openOk();
    // Keyless functions work.
    EXPECT_EQ(get(db->list())->size(), 2U);
    HWIO_EXPECT_OK(get(db->add(newSticker(3))));
    HWIO_EXPECT_OK(get(db->rename(2, "renamed")));
    EXPECT_TRUE(keysOf(*db, 2));
    // Keys do not.
    auto keys = get(db->findKeys(1));
    ASSERT_FALSE(keys);
    EXPECT_EQ(keys.error().code, ErrorCode::StickerDbKeyUnavailable);
    EXPECT_EQ(get(db->setKeys(3, keyOf(keyB), std::nullopt)).error().code,
              ErrorCode::StickerDbKeyUnavailable);
    EXPECT_EQ(get(db->info())->keyAccess, KeyAccess::Locked);
    EXPECT_EQ(get(db->info())->keySource, KeySource::Keychain);
    EXPECT_EQ(store->writes(), writesBefore);
    EXPECT_FALSE(fs::exists(StickerDatabase::keyFile(dir())));
    // The keychain comes back: unlockKeys() reads the same key.
    store->setAvailable(true);
    HWIO_ASSERT_OK(get(db->unlockKeys()));
    EXPECT_EQ(hexOf(keysOf(*db, 1)->secretKey), keyA);
}

TEST_F(KeysTest, DeletedOrWrongKeychainEntryLocksTheKeys) {
    std::string name;
    {
        auto db = openOk();
        saveKeys(*db, 1, keyA);
        name = entry(*db);
    }
    store->replaceWithRandom(name);
    {
        auto db = openOk();
        EXPECT_EQ(get(db->findKeys(1)).error().code, ErrorCode::StickerDbKeyUnavailable);
        EXPECT_NE(get(db->findKeys(1)).error().detail.find("check value"), std::string::npos);
    }
    store->erase(name);
    auto db = openOk();
    EXPECT_EQ(get(db->findKeys(1)).error().code, ErrorCode::StickerDbKeyUnavailable);
    EXPECT_EQ(store->size(), 0U); // no second key was created
    RawConnection raw(file());
    EXPECT_EQ(
        raw.value(QStringLiteral("SELECT value FROM meta WHERE key = 'key_source'")).toString(),
        QStringLiteral("keychain"));
}

TEST_F(KeysTest, KeychainDatabaseOpenedWithoutKeychainStaysLocked) {
    {
        auto db = openOk();
        saveKeys(*db, 1, keyA);
    }
    auto db = openOk(Keychain::None);
    EXPECT_EQ(get(db->findKeys(1)).error().code, ErrorCode::StickerDbKeyUnavailable);
    EXPECT_FALSE(fs::exists(StickerDatabase::keyFile(dir())));
}

TEST_F(KeysTest, MissingKeyFileLocksTheKeysAndIsNotRecreated) {
    {
        auto db = openOk(Keychain::None);
        saveKeys(*db, 1, keyA);
    }
    fs::remove(StickerDatabase::keyFile(dir()));
    auto db = openOk(Keychain::None);
    EXPECT_EQ(get(db->findKeys(1)).error().code, ErrorCode::StickerDbKeyUnavailable);
    EXPECT_FALSE(fs::exists(StickerDatabase::keyFile(dir())));
    EXPECT_EQ(store->size(), 0U);
}

TEST_F(KeysTest, KeychainRefusalAtCreationLeavesNoKeyUntilItWorks) {
    store->failNextWrite(KeychainFailure::AccessDenied);
    auto db = openOk();
    EXPECT_EQ(get(db->info())->keySource, KeySource::None);
    EXPECT_FALSE(fs::exists(StickerDatabase::keyFile(dir()))); // not a reason for the key file
    HWIO_ASSERT_OK(get(db->add(newSticker(1))));
    EXPECT_EQ(get(db->setKeys(1, keyOf(keyA), std::nullopt)).error().code,
              ErrorCode::StickerDbKeyUnavailable);
    HWIO_ASSERT_OK(get(db->unlockKeys()));
    EXPECT_EQ(get(db->info())->keySource, KeySource::Keychain);
    saveKeys(*db, 1, keyA);
    EXPECT_EQ(hexOf(keysOf(*db, 1)->secretKey), keyA);
}

TEST_F(KeysTest, TwoDatabasesCreatedAtOnceShareOneMasterKey) {
    std::unique_ptr<StickerDatabase> a;
    std::unique_ptr<StickerDatabase> b;
    std::thread other([&] { a = openOk(); });
    b = openOk();
    other.join();
    ASSERT_TRUE(a && b);
    EXPECT_EQ(store->size(), 1U);
    saveKeys(*a, 1, keyA);
    saveKeys(*b, 2, keyB);
    EXPECT_EQ(hexOf(keysOf(*a, 2)->secretKey), keyB);
    EXPECT_EQ(hexOf(keysOf(*b, 1)->secretKey), keyA);
}

TEST_F(KeysTest, MoveFromKeyFileToKeychainReencryptsEverything) {
    {
        auto db = openOk(Keychain::None);
        saveKeys(*db, 1, keyA, keyB);
        saveKeys(*db, 2, keyC);
        HWIO_ASSERT_OK(get(db->stageNewSecret(2, keyOf(keyA))));
    }
    QByteArray before;
    {
        RawConnection raw(file());
        before = raw.value(QStringLiteral("SELECT secret_key FROM sticker WHERE serial = 1"))
                     .toByteArray();
    }
    auto db = openOk();
    EXPECT_EQ(get(db->info())->keySource, KeySource::File);
    HWIO_ASSERT_OK(get(db->protectWithKeychain()));
    EXPECT_EQ(get(db->info())->keySource, KeySource::Keychain);
    EXPECT_FALSE(fs::exists(StickerDatabase::keyFile(dir())));
    EXPECT_TRUE(store->contains(entry(*db)));
    EXPECT_EQ(hexOf(keysOf(*db, 1)->vendorKey), keyB);
    EXPECT_EQ(hexOf(keysOf(*db, 2)->previousSecretKey), keyC);
    {
        RawConnection raw(file());
        EXPECT_NE(raw.value(QStringLiteral("SELECT secret_key FROM sticker WHERE serial = 1"))
                      .toByteArray(),
                  before);
    }
    db.reset();
    auto reopened = openOk();
    EXPECT_EQ(hexOf(keysOf(*reopened, 1)->secretKey), keyA);
    EXPECT_EQ(get(reopened->protectWithKeychain()).error().code, ErrorCode::UsageInvalidArgument);
    reopened.reset();
    auto withoutKeychain = openOk(Keychain::None);
    EXPECT_EQ(get(withoutKeychain->findKeys(1)).error().code, ErrorCode::StickerDbKeyUnavailable);
}

TEST_F(KeysTest, FailedMoveToKeychainChangesNothing) {
    {
        auto db = openOk(Keychain::None);
        saveKeys(*db, 1, keyA);
    }
    auto db = openOk();
    store->failNextWrite(KeychainFailure::Timeout);
    EXPECT_EQ(get(db->protectWithKeychain()).error().code, ErrorCode::StickerDbKeyUnavailable);
    EXPECT_EQ(get(db->info())->keySource, KeySource::File);
    EXPECT_TRUE(fs::exists(StickerDatabase::keyFile(dir())));
    EXPECT_EQ(store->size(), 0U);
    EXPECT_EQ(hexOf(keysOf(*db, 1)->secretKey), keyA);
}

TEST_F(KeysTest, CiphertextMovedToAnotherRowOrColumnDoesNotOpen) {
    auto db = openOk();
    saveKeys(*db, 1, keyA, keyB);
    saveKeys(*db, 2, keyC);
    {
        RawConnection raw(file());
        ASSERT_TRUE(raw.exec(QStringLiteral("UPDATE sticker SET secret_key = (SELECT secret_key "
                                            "FROM sticker WHERE serial = 1) WHERE serial = 2")));
    }
    auto moved = get(db->findKeys(2));
    ASSERT_FALSE(moved);
    EXPECT_EQ(moved.error().code, ErrorCode::CryptoAuthFailed);
    {
        RawConnection raw(file());
        ASSERT_TRUE(raw.exec(
            QStringLiteral("UPDATE sticker SET secret_key = vendor_key WHERE serial = 1")));
    }
    EXPECT_EQ(get(db->findKeys(1)).error().code, ErrorCode::CryptoAuthFailed);
}

TEST_F(KeysTest, CiphertextMovedToAnotherDatabaseDoesNotOpen) {
    const fs::path otherDir = dir().parent_path() / "other";
    {
        auto db = openOk(Keychain::None);
        saveKeys(*db, 1, keyA);
    }
    // The other database uses the same master key (the key file is reused), so only the database
    // id in the associated data tells them apart.
    fs::create_directories(otherDir);
    fs::copy_file(StickerDatabase::keyFile(dir()), StickerDatabase::keyFile(otherDir));
    {
        auto other = open(Keychain::None, otherDir);
        ASSERT_TRUE(other);
        HWIO_ASSERT_OK(get((*other)->add(newSticker(1))));
    }
    QByteArray blob;
    {
        RawConnection raw(file());
        blob = raw.value(QStringLiteral("SELECT secret_key FROM sticker WHERE serial = 1"))
                   .toByteArray();
    }
    {
        RawConnection raw(StickerDatabase::databaseFile(otherDir));
        ASSERT_TRUE(
            raw.exec(QStringLiteral("UPDATE sticker SET secret_key = x'%1' WHERE serial = 1")
                         .arg(QString::fromLatin1(blob.toHex()))));
    }
    auto other = open(Keychain::None, otherDir);
    ASSERT_TRUE(other);
    EXPECT_EQ(get((*other)->findKeys(1)).error().code, ErrorCode::CryptoAuthFailed);
}

TEST_F(KeysTest, StageCommitAndRollbackFollowAdr0344) {
    auto db = openOk();
    saveKeys(*db, 1, keyA);
    EXPECT_EQ(get(db->stageNewSecret(9, keyOf(keyB))).error().code,
              ErrorCode::StickerUnknownDevice);
    HWIO_ASSERT_OK(get(db->stageNewSecret(1, keyOf(keyB))));
    auto keys = keysOf(*db, 1);
    EXPECT_EQ(hexOf(keys->secretKey), keyB);
    EXPECT_EQ(hexOf(keys->previousSecretKey), keyA);
    EXPECT_EQ(get(db->find(1))->value().keyState, KeyState::KeyChangeNotFinished);
    EXPECT_EQ(get(db->stageNewSecret(1, keyOf(keyC))).error().code,
              ErrorCode::UsageInvalidArgument);
    HWIO_ASSERT_OK(get(db->rollbackNewSecret(1)));
    keys = keysOf(*db, 1);
    EXPECT_EQ(hexOf(keys->secretKey), keyA);
    EXPECT_FALSE(keys->previousSecretKey);
    HWIO_ASSERT_OK(get(db->rollbackNewSecret(1))); // nothing staged: no-op
    HWIO_ASSERT_OK(get(db->stageNewSecret(1, keyOf(keyC))));
    HWIO_ASSERT_OK(get(db->commitNewSecret(1)));
    keys = keysOf(*db, 1);
    EXPECT_EQ(hexOf(keys->secretKey), keyC);
    EXPECT_FALSE(keys->previousSecretKey);
    EXPECT_EQ(get(db->find(1))->value().keyState, KeyState::KeySaved);
    HWIO_ASSERT_OK(get(db->commitNewSecret(1))); // no-op
    EXPECT_EQ(get(db->commitNewSecret(9)).error().code, ErrorCode::StickerUnknownDevice);
}

TEST_F(KeysTest, StageWhileLockedOrBusySendsNothing) {
    {
        auto db = openOk();
        saveKeys(*db, 1, keyA);
    }
    store->setAvailable(false);
    {
        auto db = openOk();
        EXPECT_EQ(get(db->stageNewSecret(1, keyOf(keyB))).error().code,
                  ErrorCode::StickerDbKeyUnavailable);
    }
    store->setAvailable(true);
    auto db = open(Keychain::Fake, {}, std::chrono::milliseconds(200));
    ASSERT_TRUE(db);
    HWIO_ASSERT_OK(get((*db)->unlockKeys()));
    RawConnection raw(file());
    ASSERT_TRUE(raw.exec(QStringLiteral("BEGIN IMMEDIATE")));
    EXPECT_EQ(get((*db)->stageNewSecret(1, keyOf(keyB))).error().code, ErrorCode::StickerDbBusy);
    ASSERT_TRUE(raw.exec(QStringLiteral("ROLLBACK")));
    EXPECT_EQ(hexOf(keysOf(**db, 1)->secretKey), keyA);
}

TEST_F(KeysTest, CrashBetweenStageAndCommitKeepsBothKeys) {
    {
        auto db = openOk(Keychain::None);
        saveKeys(*db, 10, keyA);
    }
    QProcess child;
    child.start(QStringLiteral(HWIO_STICKERDB_CHILD),
                {QStringLiteral("stage-and-crash"), QString::fromStdString(dir().string()),
                 QStringLiteral("10"), QString::fromLatin1(keyB.data(), keyB.size())});
    ASSERT_TRUE(child.waitForFinished(60000));
    ASSERT_EQ(child.exitCode(), 3) << child.readAllStandardError().toStdString();
    auto db = openOk(Keychain::None);
    const auto keys = keysOf(*db, 10);
    ASSERT_TRUE(keys);
    EXPECT_EQ(hexOf(keys->secretKey), keyB);
    EXPECT_EQ(hexOf(keys->previousSecretKey), keyA);
}

TEST_F(KeysTest, SetKeysRefusesAllZeroAndCountsChanges) {
    auto db = openOk();
    EXPECT_EQ(get(db->setKeys(1, crypto::SecretKey(), std::nullopt)).error().code,
              ErrorCode::UsageInvalidArgument);
    saveKeys(*db, 1, keyA); // creates the row
    EXPECT_EQ(get(db->info())->keysChangedSinceExport, 1U);
    saveKeys(*db, 1, keyA); // unchanged
    EXPECT_EQ(get(db->info())->keysChangedSinceExport, 1U);
    saveKeys(*db, 1, keyB);
    EXPECT_EQ(get(db->info())->keysChangedSinceExport, 2U);
    EXPECT_EQ(get(db->info())->withKey, 1U);
}

} // namespace
} // namespace hwio::stickerdb::test
