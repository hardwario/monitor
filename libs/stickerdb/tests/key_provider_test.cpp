// Plan 0068 step B4: the database as a sticker::IKeyProvider (DatabaseKeyProvider, ADR-0344's
// ordering kept by ADR-0463) and the process's database host (StickerDatabaseHost: lazy open on
// its own thread, the test key file of D18, the one-time import of D22). Every test uses a
// temporary folder and FakeKeychain.

#include "hwio/core/error.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/database_key_provider.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"
#include "test_support.h"

#include <QFile>
#include <QIODevice>
#include <QProcess>
#include <QString>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifndef HWIO_STICKERDB_CHILD
#error "HWIO_STICKERDB_CHILD must be defined (libs/stickerdb/tests/CMakeLists.txt)"
#endif

namespace hwio::stickerdb::test {
namespace {

namespace fs = std::filesystem;

class KeyProviderTest : public DatabaseTest {
protected:
    static void saveKeys(StickerDatabase& db, std::uint32_t serial, std::string_view secret) {
        auto saved = get(db.setKeys(serial, keyOf(secret), std::nullopt));
        ASSERT_TRUE(saved) << saved.error().detail;
    }

    void writeText(const fs::path& path, std::string_view text) {
        QFile file(QString::fromStdString(path.string()));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(text.data(), static_cast<qint64>(text.size()));
    }

    // A host whose database is this test's folder (FakeKeychain); counts the opens.
    std::unique_ptr<StickerDatabaseHost> host(fs::path testKeyFile = {}) {
        StickerDatabaseHost::Options options;
        options.open = [this]() {
            ++m_opens;
            return open();
        };
        options.testKeyFile = std::move(testKeyFile);
        return std::make_unique<StickerDatabaseHost>(std::move(options));
    }

    [[nodiscard]] int opens() const { return m_opens.load(); }

private:
    std::atomic<int> m_opens{0};
};

TEST_F(KeyProviderTest, FindReturnsTheSavedKeysAndNothingForAnUnknownSerial) {
    auto db = openOk();
    saveKeys(*db, 7, keyA);
    DatabaseKeyProvider provider(*db);
    sticker::IKeyProvider& keys = provider;
    const auto found = keys.find(7);
    ASSERT_TRUE(found);
    EXPECT_EQ(hexOf(found->secretKey), keyA);
    EXPECT_FALSE(keys.find(8));
    EXPECT_FALSE(provider.lastError()); // not saved is not an error
}

TEST_F(KeyProviderTest, StageCommitAndRollbackGoThroughTheDatabase) {
    auto db = openOk();
    saveKeys(*db, 1, keyA);
    DatabaseKeyProvider provider(*db);
    sticker::IKeyProvider& keys = provider;
    EXPECT_EQ(keys.stageNewSecret(9, keyOf(keyB)).error().code, ErrorCode::StickerUnknownDevice);
    ASSERT_TRUE(isOk(keys.stageNewSecret(1, keyOf(keyB))));
    // Saved before the command would be sent: the database has both keys.
    {
        auto other = keysOf(*db, 1);
        EXPECT_EQ(hexOf(other.secretKey), keyB);
        EXPECT_EQ(hexOf(other.previousSecretKey), keyA);
    }
    EXPECT_EQ(keys.stageNewSecret(1, keyOf(keyC)).error().code, ErrorCode::UsageInvalidArgument);
    ASSERT_TRUE(isOk(keys.rollbackNewSecret(1)));
    EXPECT_EQ(hexOf(keys.find(1)->secretKey), keyA);
    EXPECT_FALSE(keys.find(1)->previousSecretKey);
    ASSERT_TRUE(isOk(keys.stageNewSecret(1, keyOf(keyC))));
    ASSERT_TRUE(isOk(keys.commitNewSecret(1)));
    EXPECT_EQ(hexOf(keys.find(1)->secretKey), keyC);
    EXPECT_FALSE(keys.find(1)->previousSecretKey);
    EXPECT_EQ(rowOf(*db, 1).keyState, KeyState::KeySaved);
}

TEST_F(KeyProviderTest, LockedKeysAreTheDatabaseErrorNotAnUnknownDevice) {
    {
        auto db = openOk();
        saveKeys(*db, 1, keyA);
    }
    store().setAvailable(false); // the keychain of the database is not reachable
    auto db = openOk();
    DatabaseKeyProvider provider(*db);
    const auto looked = provider.lookup(1);
    ASSERT_FALSE(looked);
    EXPECT_EQ(looked.error().code, ErrorCode::StickerDbKeyUnavailable);
    EXPECT_FALSE(provider.find(1));
    ASSERT_TRUE(provider.lastError());
    EXPECT_EQ(provider.lastError()->code, ErrorCode::StickerDbKeyUnavailable);
    EXPECT_EQ(provider.stageNewSecret(1, keyOf(keyB)).error().code,
              ErrorCode::StickerDbKeyUnavailable);
    // Keyless functions still work.
    EXPECT_TRUE(isOk(get(db->recordRead(2, sticker::proto::BasicInfo{}, std::nullopt))));
}

TEST_F(KeyProviderTest, CrashBetweenStageAndCommitThroughTheProviderKeepsBothKeys) {
    {
        auto db = openOk(Keychain::None);
        saveKeys(*db, 10, keyA);
    }
    QProcess child;
    child.start(QStringLiteral(HWIO_STICKERDB_CHILD),
                {QStringLiteral("provider-stage-and-crash"), QString::fromStdString(dir().string()),
                 QStringLiteral("10"), QString::fromLatin1(keyB.data(), keyB.size())});
    ASSERT_TRUE(child.waitForFinished(60000));
    ASSERT_EQ(child.exitCode(), 3) << child.readAllStandardError().toStdString();
    auto db = openOk(Keychain::None);
    DatabaseKeyProvider provider(*db);
    const auto keys = provider.find(10);
    ASSERT_TRUE(keys);
    EXPECT_EQ(hexOf(keys->secretKey), keyB);
    EXPECT_EQ(hexOf(keys->previousSecretKey), keyA);
}

TEST_F(KeyProviderTest, HostOpensTheDatabaseLazilyOnceAndAnswersOnFutures) {
    auto h = host();
    EXPECT_EQ(opens(), 0);
    ASSERT_TRUE(isOk(get(h->recordRead(5, sticker::proto::BasicInfo{}, std::nullopt))));
    EXPECT_EQ(opens(), 1);
    auto found = get(h->findKeys(5));
    ASSERT_TRUE(isOk(found));
    ASSERT_TRUE(found->has_value()); // D23: the read created a keyless row
    EXPECT_FALSE((*found)->secretKey);
    EXPECT_FALSE(get(h->findKeys(6)).value().has_value());
    ASSERT_TRUE(isOk(get(h->run<void>(
        [](StickerDatabase& db) { return db.setKeys(5, keyOf(keyA), std::nullopt).get(); }))));
    ASSERT_TRUE(isOk(get(h->stageNewSecret(5, keyOf(keyB)))));
    ASSERT_TRUE(isOk(get(h->commitNewSecret(5))));
    EXPECT_EQ(hexOf(get(h->findKeys(5)).value()->secretKey), keyB);
    ASSERT_TRUE(isOk(get(h->recordResult(5, "written", std::nullopt))));
    EXPECT_EQ(opens(), 1);
    h.reset();
    auto db = openOk();
    EXPECT_EQ(rowOf(*db, 5).lastResult, "written");
}

TEST_F(KeyProviderTest, HostRemembersAFailedOpen) {
    StickerDatabaseHost::Options options;
    std::atomic<int> calls{0};
    options.open = [&calls]() -> Result<std::unique_ptr<StickerDatabase>> {
        ++calls;
        return std::unexpected(makeError(ErrorCode::StickerDbUnavailable, "damaged"));
    };
    StickerDatabaseHost h(std::move(options));
    EXPECT_EQ(get(h.findKeys(1)).error().code, ErrorCode::StickerDbUnavailable);
    EXPECT_EQ(get(h.recordRead(1, sticker::proto::BasicInfo{}, std::nullopt)).error().code,
              ErrorCode::StickerDbUnavailable);
    EXPECT_EQ(calls.load(), 1);
}

TEST_F(KeyProviderTest, HostWithoutDatabaseRefusesDatabaseRequests) {
    StickerDatabaseHost h(StickerDatabaseHost::Options{});
    EXPECT_EQ(get(h.findKeys(1)).error().code, ErrorCode::StickerDbUnavailable);
}

TEST_F(KeyProviderTest, HostTestKeyFileIsTheKeyProviderAndIsWrittenByAKeyChange) {
    const fs::path file = dir().parent_path() / "keys.csv";
    writeText(file, "serial,name,secret_key\n2162190413,Front door,"
                    "000102030405060708090a0b0c0d0e0f\n");
    auto h = host(file);
    auto found = get(h->findKeys(2162190413));
    ASSERT_TRUE(isOk(found));
    ASSERT_TRUE(found->has_value());
    EXPECT_EQ((*found)->name, "Front door");
    EXPECT_EQ(hexOf((*found)->secretKey), keyA);
    EXPECT_EQ(opens(), 0); // keys from the file need no database
    ASSERT_TRUE(isOk(get(h->stageNewSecret(2162190413, keyOf(keyB)))));
    EXPECT_TRUE(readFile(file).contains("previous_secret_key"));
    ASSERT_TRUE(isOk(get(h->rollbackNewSecret(2162190413))));
    EXPECT_EQ(hexOf(get(h->findKeys(2162190413)).value()->secretKey), keyA);
    // Back to the database (empty: not saved).
    ASSERT_TRUE(isOk(get(h->setTestKeyFile({}))));
    EXPECT_FALSE(get(h->findKeys(2162190413)).value().has_value());
    EXPECT_EQ(opens(), 1);
}

TEST_F(KeyProviderTest, KeyFileIsImportedOnceIntoAnEmptyDatabaseOnly) {
    const fs::path file = dir().parent_path() / "old-keys.csv";
    const std::string text = "serial,name,secret_key,vendor_key\n1,One,"
                             "000102030405060708090a0b0c0d0e0f,101112131415161718191a1b1c1d1e1f\n"
                             "2,Two,abcdef0123456789abcdef0123456789,\n";
    writeText(file, text);
    {
        auto h = host();
        auto imported = get(h->importKeyFileOnce(file));
        ASSERT_TRUE(isOk(imported));
        EXPECT_EQ(imported->outcome, KeyFileImport::Outcome::Imported);
        EXPECT_EQ(imported->stickers, 2U);
        EXPECT_EQ(hexOf(get(h->findKeys(1)).value()->vendorKey), keyB);
        EXPECT_EQ(hexOf(get(h->findKeys(2)).value()->secretKey), keyC);
        // Not empty any more: a second import changes nothing.
        auto again = get(h->importKeyFileOnce(file));
        ASSERT_TRUE(isOk(again));
        EXPECT_EQ(again->outcome, KeyFileImport::Outcome::NotEmpty);
    }
    EXPECT_EQ(readFile(file).toStdString(), text); // the file is never changed
}

TEST_F(KeyProviderTest, UnreadableKeyFileIsNotImported) {
    auto h = host();
    auto missing = get(h->importKeyFileOnce(dir().parent_path() / "missing.csv"));
    ASSERT_TRUE(isOk(missing));
    EXPECT_EQ(missing->outcome, KeyFileImport::Outcome::Unreadable);
    ASSERT_TRUE(missing->error);
    const fs::path garbage = dir().parent_path() / "garbage.csv";
    writeText(garbage, "not,a,key,file\n");
    auto invalid = get(h->importKeyFileOnce(garbage));
    ASSERT_TRUE(isOk(invalid));
    EXPECT_EQ(invalid->outcome, KeyFileImport::Outcome::Unreadable);
    EXPECT_EQ(
        get(h->run<DatabaseInfo>([](StickerDatabase& db) { return db.info().get(); }))->stickers,
        0U);
}

TEST_F(KeyProviderTest, HostClosingAnswersQueuedRequestsWithCancelled) {
    auto started = std::make_shared<std::promise<void>>();
    std::future<void> running = started->get_future();
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
    std::future<Status> blocked;
    std::future<Result<std::optional<sticker::DeviceKeys>>> queued;
    {
        auto h = host();
        blocked = h->run<void>([started, released](StickerDatabase& /*db*/) -> Status {
            started->set_value();
            released.wait();
            return {};
        });
        queued = h->findKeys(1);
        running.wait(); // the first request runs; the second waits in the queue
        // Released only while the destructor below already asked the host to stop.
        const std::jthread releaser([&release] {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            release.set_value();
        });
        h.reset();
    }
    EXPECT_TRUE(isOk(get(std::move(blocked))));
    const auto answer = get(std::move(queued));
    ASSERT_FALSE(answer); // never a broken promise
    EXPECT_EQ(answer.error().code, ErrorCode::Cancelled);
}

} // namespace
} // namespace hwio::stickerdb::test
