// The Doctor checks of the database of saved STICKERs (plan 0068 E2, ADR-0463, ADR-0464, ADR-0467):
// `sticker-database` and `sticker-key-protection` on a temporary database with the fake keychain
// (D18: never the user's folder or the OS keychain).

#include "fake/fake_keychain.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/crypto_library.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/diag/check.h"
#include "hwio/diag/environment.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/keychain.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"

#include <QFile>
#include <QIODevice>
#include <QTemporaryDir>
#include <QtSystemDetection>

#include <gtest/gtest.h>

#ifdef Q_OS_LINUX
#include <unistd.h>
#endif

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using hwio::ErrorCode;
using hwio::diag::CheckResult;
using hwio::diag::CheckRunner;
using hwio::diag::CheckStatus;
using hwio::stickerdb::FakeKeychain;
using hwio::stickerdb::FakeKeychainStore;
using hwio::stickerdb::StickerDatabase;
using hwio::stickerdb::StickerDatabaseHost;

constexpr std::uint32_t serial = 2162190413;
constexpr const char* secretHex = "000102030405060708090a0b0c0d0e0f";
constexpr const char* stickerName = "Front door";

hwio::crypto::SecretKey secretKey() {
    std::array<std::byte, hwio::crypto::SecretKey::size> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes.at(i) = static_cast<std::byte>(i);
    }
    return hwio::crypto::SecretKey::fromBytes(bytes);
}

class StickerChecks : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(m_dir.isValid());
        if (!hwio::crypto::CryptoLibrary::instance()) {
            GTEST_SKIP() << "OpenSSL 3 libcrypto is not available";
        }
    }

    [[nodiscard]] fs::path directory() const {
        return fs::path(m_dir.path().toStdU16String()) / "stickers";
    }
    [[nodiscard]] const std::shared_ptr<FakeKeychainStore>& keychain() const { return m_keychain; }
    [[nodiscard]] int opened() const { return m_opened->load(); }

    [[nodiscard]] StickerDatabase::Options databaseOptions() const {
        StickerDatabase::Options options;
        options.directory = directory();
        options.keychain = std::make_unique<FakeKeychain>(m_keychain);
        return options;
    }

    // A database with one saved STICKER (name and secret key), closed again.
    void createDatabaseWithOneKey() const {
        auto db = StickerDatabase::open(databaseOptions());
        ASSERT_TRUE(db) << hwio::idOf(db.error().code) << ": " << db.error().detail;
        hwio::stickerdb::NewSticker sticker;
        sticker.serial = serial;
        sticker.name = stickerName;
        sticker.tags = {"hall"};
        ASSERT_TRUE((*db)->add(std::move(sticker)).get());
        ASSERT_TRUE((*db)->setKeys(serial, secretKey(), std::nullopt).get());
    }

    // The process's host as the apps make it (directory known, opened on the first request).
    [[nodiscard]] std::shared_ptr<StickerDatabaseHost> host() const {
        StickerDatabaseHost::Options options;
        options.directory = directory();
        options.open = [this]() -> hwio::Result<std::unique_ptr<StickerDatabase>> {
            ++*m_opened;
            return StickerDatabase::open(databaseOptions());
        };
        return std::make_shared<StickerDatabaseHost>(std::move(options));
    }

    // Only the two STICKER checks of the environment list.
    [[nodiscard]] static std::vector<CheckResult>
    run(std::shared_ptr<StickerDatabaseHost> stickers) {
        hwio::diag::EnvironmentContext context;
        context.stickers = std::move(stickers);
        std::vector<hwio::diag::Check> checks;
        for (hwio::diag::Check& check : hwio::diag::environmentChecks(context)) {
            if (check.id.starts_with("sticker-")) {
                checks.push_back(std::move(check));
            }
        }
        return CheckRunner::run(checks, {});
    }

    [[nodiscard]] static const CheckResult& find(const std::vector<CheckResult>& results,
                                                 const std::string& id) {
        for (const CheckResult& result : results) {
            if (result.id == id) {
                return result;
            }
        }
        static const CheckResult none;
        ADD_FAILURE() << "no result " << id;
        return none;
    }

    // Nothing that identifies a STICKER or its key is in a result (the diagnostic report has them).
    static void expectNoStickerData(const std::vector<CheckResult>& results) {
        for (const CheckResult& result : results) {
            for (const std::string& text : {result.result, result.title}) {
                EXPECT_EQ(text.find("2162190413"), std::string::npos) << text;
                EXPECT_EQ(text.find(stickerName), std::string::npos) << text;
                EXPECT_EQ(text.find("hall"), std::string::npos) << text;
                EXPECT_EQ(text.find(secretHex), std::string::npos) << text;
            }
        }
    }

private:
    QTemporaryDir m_dir;
    std::shared_ptr<FakeKeychainStore> m_keychain = std::make_shared<FakeKeychainStore>();
    std::shared_ptr<std::atomic<int>> m_opened = std::make_shared<std::atomic<int>>(0);
};

TEST_F(StickerChecks, BothAreInTheListInThisOrder) {
    const std::vector<std::string> ids = hwio::diag::environmentCheckIds();
    ASSERT_GE(ids.size(), 2U);
    EXPECT_EQ(ids.at(ids.size() - 2), "sticker-database");
    EXPECT_EQ(ids.back(), "sticker-key-protection");
    EXPECT_LE(ids.size(), hwio::diag::maxChecks);
}

TEST_F(StickerChecks, WithoutADatabaseInTheProcessBothAreSkipped) {
    const auto none = run(nullptr);
    EXPECT_EQ(find(none, "sticker-database").status, CheckStatus::Skipped);
    EXPECT_EQ(find(none, "sticker-key-protection").status, CheckStatus::Skipped);
    // A host without a database (a run with a test key file only).
    const auto keyFileOnly =
        run(std::make_shared<StickerDatabaseHost>(StickerDatabaseHost::Options{}));
    EXPECT_EQ(find(keyFileOnly, "sticker-database").status, CheckStatus::Skipped);
}

TEST_F(StickerChecks, AMissingDatabaseIsNotCreated) {
    const auto results = run(host());
    EXPECT_EQ(find(results, "sticker-database").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "sticker-database").result, "Not created yet (no STICKER saved)");
    EXPECT_EQ(find(results, "sticker-key-protection").status, CheckStatus::Skipped);
    EXPECT_EQ(opened(), 0);
    EXPECT_FALSE(fs::exists(directory()));
    EXPECT_EQ(keychain()->size(), 0U);
}

TEST_F(StickerChecks, KeychainDatabaseWithTheExportReminder) {
    createDatabaseWithOneKey();
    const std::shared_ptr<StickerDatabaseHost> stickers = host();
    const auto results = run(stickers);
    const CheckResult& database = find(results, "sticker-database");
    EXPECT_EQ(database.status, CheckStatus::Ok);
    EXPECT_EQ(database.title, "Saved STICKERs");
    EXPECT_EQ(database.result, "Writable, schema 1. STICKERs saved: 1, with a key: 1");
    const CheckResult& keys = find(results, "sticker-key-protection");
    EXPECT_EQ(keys.status, CheckStatus::Ok);
    EXPECT_EQ(keys.title, "STICKER key protection");
    EXPECT_TRUE(keys.result.starts_with("System keychain. The keys were never exported"))
        << keys.result;
    expectNoStickerData(results);
    EXPECT_EQ(opened(), 1);

    // A complete export with keys clears the reminder; a changed key brings it back.
    const fs::path file = directory().parent_path() / "export.csv";
    auto exported = hwio::stickerdb::takeResult(
        stickers->run<hwio::stickerdb::ExportResult>([file](StickerDatabase& db) {
            hwio::stickerdb::ExportOptions options;
            options.withKeys = true;
            options.vendorKeys = true;
            return hwio::stickerdb::takeResult(db.exportCsv(file, options));
        }));
    ASSERT_TRUE(exported) << exported.error().detail;
    EXPECT_EQ(find(run(stickers), "sticker-key-protection").result, "System keychain");
    auto changed = hwio::stickerdb::takeResult(stickers->run<void>([](StickerDatabase& db) {
        return hwio::stickerdb::takeResult(db.setKeys(serial + 1, secretKey(), std::nullopt));
    }));
    ASSERT_TRUE(changed) << changed.error().detail;
    EXPECT_EQ(find(run(stickers), "sticker-key-protection").result,
              "System keychain. Keys added or changed since the last export with keys: 1. Export "
              "the saved STICKERs with keys as a backup.");
}

TEST_F(StickerChecks, AKeyFileIsLessProtected) {
    keychain()->setAvailable(false); // no keychain here: the master key goes to master.key
    createDatabaseWithOneKey();
    const auto results = run(host());
    EXPECT_EQ(find(results, "sticker-database").status, CheckStatus::Ok);
    const CheckResult& keys = find(results, "sticker-key-protection");
    EXPECT_EQ(keys.status, CheckStatus::Ok);
    EXPECT_TRUE(keys.result.starts_with("Key file in Monitor's data folder — less protected"))
        << keys.result;
}

TEST_F(StickerChecks, AnUnreachableKeychainIsAWarning) {
    createDatabaseWithOneKey();
    keychain()->failReads(hwio::stickerdb::KeychainFailure::NoBackend); // e.g. an SSH session
    const auto results = run(host());
    EXPECT_EQ(find(results, "sticker-database").status, CheckStatus::Ok);
    const CheckResult& keys = find(results, "sticker-key-protection");
    EXPECT_EQ(keys.status, CheckStatus::Warning);
    ASSERT_TRUE(keys.error.has_value());
    EXPECT_EQ(keys.error.value_or(hwio::Error{}).code, ErrorCode::StickerDbKeyUnavailable);
    expectNoStickerData(results);
    // Reachable again: the next run unlocks the keys (no second master key).
    keychain()->failReads(std::nullopt);
    const std::size_t entries = keychain()->size();
    const auto again = run(host());
    EXPECT_EQ(find(again, "sticker-key-protection").status, CheckStatus::Ok);
    EXPECT_EQ(keychain()->size(), entries);
}

TEST_F(StickerChecks, ADamagedFileIsAWarningAndIsKept) {
    fs::create_directories(directory());
    const QByteArray garbage(4096, 'x');
    {
        QFile file(
            QString::fromStdU16String(StickerDatabase::databaseFile(directory()).u16string()));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(garbage);
    }
    const auto results = run(host());
    const CheckResult& database = find(results, "sticker-database");
    EXPECT_EQ(database.status, CheckStatus::Warning);
    ASSERT_TRUE(database.error.has_value());
    EXPECT_EQ(database.error.value_or(hwio::Error{}).code, ErrorCode::StickerDbUnavailable);
    EXPECT_EQ(find(results, "sticker-key-protection").status, CheckStatus::Skipped);
    QFile file(QString::fromStdU16String(StickerDatabase::databaseFile(directory()).u16string()));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), garbage); // reported, never recreated
}

#ifdef Q_OS_LINUX
TEST_F(StickerChecks, AReadOnlyFolderIsAWarning) {
    if (geteuid() == 0) {
        GTEST_SKIP() << "root ignores the permissions";
    }
    createDatabaseWithOneKey();
    fs::permissions(directory(), fs::perms::owner_read | fs::perms::owner_exec,
                    fs::perm_options::replace);
    const auto results = run(host());
    fs::permissions(directory(), fs::perms::owner_all, fs::perm_options::replace);
    const CheckResult& database = find(results, "sticker-database");
    EXPECT_EQ(database.status, CheckStatus::Warning);
    ASSERT_TRUE(database.error.has_value());
    EXPECT_EQ(database.error.value_or(hwio::Error{}).code, ErrorCode::StickerDbUnavailable);
}
#endif

} // namespace
