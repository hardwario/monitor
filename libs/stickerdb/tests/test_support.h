#pragma once

// Test support of libs/stickerdb: every test uses a temporary folder and a FakeKeychain (plan 0068
// D18: no test touches the OS keychain or the user's database).

#include "fake/fake_keychain.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/crypto_library.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_store.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"

#include <QFile>
#include <QIODevice>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QTemporaryDir>
#include <QUuid>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::stickerdb::test {

template <class T> T get(std::future<T> future) { return future.get(); }

// Success, or the error id and detail in the failure message.
template <class T>::testing::AssertionResult isOk(const Result<T>& result) {
    if (result) {
        return ::testing::AssertionSuccess();
    }
    return ::testing::AssertionFailure()
           << idOf(result.error().code) << ": " << result.error().detail;
}

inline NewSticker newSticker(std::uint32_t serial, std::string name = {},
                             std::vector<std::string> tags = {}) {
    NewSticker out;
    out.serial = serial;
    out.name = std::move(name);
    out.tags = std::move(tags);
    return out;
}

inline ListQuery textQuery(std::string text) {
    ListQuery out;
    out.text = std::move(text);
    return out;
}

inline ListQuery tagQuery(std::string tag) {
    ListQuery out;
    out.tag = std::move(tag);
    return out;
}

inline ExportOptions exportOptions(bool withKeys, bool vendorKeys = false, bool tags = true,
                                   std::optional<std::vector<std::uint32_t>> serials = {}) {
    ExportOptions out;
    out.withKeys = withKeys;
    out.vendorKeys = vendorKeys;
    out.tags = tags;
    out.serials = std::move(serials);
    return out;
}

// The saved row (a default one with a test failure when it is missing).
inline StickerSummary rowOf(StickerDatabase& db, std::uint32_t serial) {
    auto found = db.find(serial).get();
    if (!found || !found->has_value()) {
        ADD_FAILURE() << "STICKER " << serial << " is not saved";
        return {};
    }
    return **found;
}

// The keys of a saved row (empty ones with a test failure when they cannot be read).
inline sticker::DeviceKeys keysOf(StickerDatabase& db, std::uint32_t serial) {
    auto found = db.findKeys(serial).get();
    if (!found || !found->has_value()) {
        ADD_FAILURE() << "no keys of " << serial << (found ? "" : ": " + found.error().detail);
        return {};
    }
    return std::move(**found);
}

inline crypto::SecretKey keyOf(std::string_view hex) { return *crypto::SecretKey::fromHex(hex); }

inline std::string hexOf(const std::optional<crypto::SecretKey>& key) {
    return key ? key->toHexForStorage() : std::string();
}

inline QByteArray readFile(const std::filesystem::path& path) {
    QFile file(QString::fromStdString(path.string()));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

// A raw second connection to the database file, on the test thread (as another program would
// have it). Removed in the destructor.
class RawConnection {
public:
    explicit RawConnection(const std::filesystem::path& file)
        : m_name(QUuid::createUuid().toString()) {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        db.setDatabaseName(QString::fromStdString(file.string()));
        m_open = db.open();
    }
    ~RawConnection() {
        {
            QSqlDatabase db = QSqlDatabase::database(m_name, false);
            db.close();
        }
        QSqlDatabase::removeDatabase(m_name);
    }
    RawConnection(const RawConnection&) = delete;
    RawConnection& operator=(const RawConnection&) = delete;
    RawConnection(RawConnection&&) = delete;
    RawConnection& operator=(RawConnection&&) = delete;

    [[nodiscard]] bool isOpen() const { return m_open; }
    // Runs one statement; false on an error.
    bool exec(const QString& statement) {
        QSqlQuery query(QSqlDatabase::database(m_name, false));
        return query.exec(statement);
    }
    // The first column of the first row of `statement` (an invalid QVariant when none).
    QVariant value(const QString& statement) {
        QSqlQuery query(QSqlDatabase::database(m_name, false));
        if (!query.exec(statement) || !query.next()) {
            return {};
        }
        return query.value(0);
    }

private:
    QString m_name;
    bool m_open = false;
};

class DatabaseTest : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(m_tmp.isValid());
        if (!crypto::CryptoLibrary::instance()) {
            GTEST_SKIP() << "libcrypto 3 is not installed";
        }
    }

    [[nodiscard]] std::filesystem::path dir() const {
        return std::filesystem::path(m_tmp.path().toStdString()) / "stickers";
    }

    [[nodiscard]] std::filesystem::path file() const {
        return StickerDatabase::databaseFile(dir());
    }

    enum class Keychain : std::uint8_t { Fake, None };

    Result<std::unique_ptr<StickerDatabase>>
    open(Keychain keychain = Keychain::Fake, std::filesystem::path directory = {},
         std::chrono::milliseconds busyTimeout = StickerDatabase::defaultBusyTimeout,
         Retention retention = Retention::Days90) {
        StickerDatabase::Options options;
        options.directory = directory.empty() ? dir() : std::move(directory);
        if (keychain == Keychain::Fake) {
            options.keychain = std::make_unique<FakeKeychain>(m_store);
        }
        options.busyTimeout = busyTimeout;
        options.retention = retention;
        options.clock = [this] { return TimePoint(std::chrono::milliseconds(m_nowMs.load())); };
        return StickerDatabase::open(std::move(options));
    }

    std::unique_ptr<StickerDatabase> openOk(Keychain keychain = Keychain::Fake) {
        auto db = open(keychain);
        EXPECT_TRUE(db) << (db ? "" : db.error().detail);
        return db ? std::move(*db) : nullptr;
    }

    void advance(std::chrono::milliseconds by) { m_nowMs += by.count(); }

    // The fake OS keychain of this test (shared by every database it opens).
    [[nodiscard]] FakeKeychainStore& store() { return *m_store; }

private:
    std::shared_ptr<FakeKeychainStore> m_store = std::make_shared<FakeKeychainStore>();
    QTemporaryDir m_tmp;
    // 2026-12-04 00:00 UTC.
    std::atomic<long long> m_nowMs{1'796'342'400'000};
};

inline constexpr std::string_view keyA = "000102030405060708090a0b0c0d0e0f";
inline constexpr std::string_view keyB = "101112131415161718191a1b1c1d1e1f";
inline constexpr std::string_view keyC = "abcdef0123456789abcdef0123456789";

} // namespace hwio::stickerdb::test
