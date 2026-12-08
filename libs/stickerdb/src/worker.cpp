#include "worker.h"

#include "change_log.h"
#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/log.h"
#include "hwio/core/owner_only.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"
#include "hwio/crypto/crypto_library.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/keychain.h"
#include "hwio/stickerdb/types.h"
#include "key_vault.h"
#include "sql.h"
#include "text_rules.h"
#include "worker_util.h"

#include <QByteArray>
#include <QFile>
#include <QFileDevice>
#include <QIODevice>
#include <QLoggingCategory>
#include <QMetaType>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QStringLiteral>
#include <QUuid>
#include <QVariant>
#include <QtLogging>
#include <QtTranslation>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace hwio::stickerdb {

namespace {

namespace fs = std::filesystem;
using util::fromBlob;
using util::fromMs;
using util::toBlob;
using util::toMs;

constexpr std::string_view colSecret = "secret_key";
constexpr std::string_view colPrevious = "previous_secret_key";
constexpr std::string_view colVendor = "vendor_key";

std::uint64_t nextConnectionNumber() {
    static std::atomic<std::uint64_t> counter{0};
    return counter.fetch_add(1);
}

Error unknownDevice(std::uint32_t serial) {
    Error error = makeError(ErrorCode::StickerUnknownDevice, std::to_string(serial));
    setText(error, ErrorText::Message, "hwio::stickerdb",
            QT_TRANSLATE_NOOP("hwio::stickerdb", "STICKER %1 is not saved."), {serial});
    return error;
}

Error databaseFull() {
    return util::invalidArgument(
        QT_TRANSLATE_NOOP("hwio::stickerdb",
                          "The database of saved STICKERs is full (at most %1 STICKERs)."),
        {static_cast<qulonglong>(maxStickers)});
}

Error tooManyTags() {
    return util::invalidArgument(
        QT_TRANSLATE_NOOP("hwio::stickerdb", "A STICKER can have at most %1 tags."),
        {static_cast<qulonglong>(maxTagsPerSticker)});
}

Error invalidName() {
    return util::invalidArgument(
        QT_TRANSLATE_NOOP(
            "hwio::stickerdb",
            "The name is too long (at most %1 bytes) or contains control characters."),
        {static_cast<qulonglong>(maxNameLength)});
}

Error invalidSerial() {
    return util::invalidArgument(
        QT_TRANSLATE_NOOP("hwio::stickerdb", "The serial must be a number from 1 to 4294967295."),
        {});
}

std::string firmwareText(const sticker::proto::BasicInfo& info) {
    return std::format("{}.{}.{}", info.fwMajor, info.fwMinor, info.fwPatch);
}

std::optional<std::uint32_t> optionalUint(const QVariant& value) {
    if (value.isNull()) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value.toLongLong());
}

QVariant toVariant(std::optional<std::uint32_t> value) {
    return value ? QVariant(static_cast<qlonglong>(*value)) : QVariant();
}

KeyState keyStateOf(bool secret, bool previous) {
    if (previous) {
        return KeyState::KeyChangeNotFinished;
    }
    return secret ? KeyState::KeySaved : KeyState::NoKey;
}

int retentionDays(Retention retention) {
    switch (retention) {
    case Retention::Off:
        return 0;
    case Retention::Days30:
        return 30;
    case Retention::Days60:
        return 60;
    case Retention::Days90:
        return 90;
    }
    return 0;
}

} // namespace

// ---- lifetime ---------------------------------------------------------------------------------

Worker::Worker(Config config)
    : m_config(std::move(config)),
      m_connection(QStringLiteral("hwio-stickerdb-%1").arg(nextConnectionNumber())) {
    if (!m_config.clock) {
        m_config.clock = [] { return Clock::now(); };
    }
}

Worker::~Worker() {
    {
        QSqlDatabase database = QSqlDatabase::database(m_connection, false);
        if (database.isOpen()) {
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connection);
}

QSqlDatabase Worker::db() const { return QSqlDatabase::database(m_connection, false); }

TimePoint Worker::now() const { return m_config.clock(); }

std::string Worker::databaseFile() const {
    return (m_config.directory / "stickers.sqlite").string();
}

std::string Worker::keyFile() const { return (m_config.directory / "master.key").string(); }

std::string Worker::keychainEntry() const { return "sticker-db/" + m_databaseId; }

Status Worker::open() {
    if (auto prepared = prepareFiles(); !prepared) {
        return prepared;
    }
    if (auto opened = openConnection(); !opened) {
        return opened;
    }
    if (auto migrated = createOrMigrate(); !migrated) {
        return migrated;
    }
    // The change logs are pruned when an entry is appended and by setRetention(), not here: an
    // open takes no write lock unless the master key still has to be set up.
    auto source = meta("key_source");
    if (!source) {
        return std::unexpected(std::move(source).error());
    }
    if (source->has_value()) {
        return {};
    }
    return setUpMasterKey(); // checks key_source again inside the write lock
}

Status Worker::prepareFiles() {
    std::error_code ec;
    const fs::path& dir = m_config.directory;
    if (!fs::exists(dir, ec)) {
        fs::create_directories(dir, ec);
        if (ec) {
            return std::unexpected(
                makeError(ErrorCode::StickerDbUnavailable,
                          std::format("cannot create {}: {}", dir.string(), ec.message())));
        }
#ifndef _WIN32
        // ADR-0463: the folder of the database and the key file is the user's only.
        fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
        if (ec) {
            qCWarning(log::lcSticker).noquote()
                << "Saved STICKERs: cannot restrict the folder:" << util::text(ec.message());
        }
#endif
    }
    // The file exists with user-only permissions before SQLite opens it, so that the -wal and -shm
    // files SQLite creates get the same mode. An existing file is tightened again.
    QFile file(util::text(databaseFile()));
    if (!file.exists()) {
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            if (!file.exists()) { // not created by another process in the meantime
                return std::unexpected(makeError(ErrorCode::StickerDbUnavailable,
                                                 "cannot create stickers.sqlite: " +
                                                     file.errorString().toStdString()));
            }
        } else {
            restrictToOwner(file);
            file.close();
        }
    }
#ifndef _WIN32
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        qCWarning(log::lcSticker).noquote()
            << "Saved STICKERs: cannot restrict the file:" << file.errorString();
    }
#endif
    return {};
}

Status Worker::openConnection() {
    QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    if (!database.isValid()) {
        return std::unexpected(makeError(ErrorCode::StickerDbUnavailable,
                                         "the Qt SQLite driver (sqldrivers/qsqlite) is missing"));
    }
    database.setDatabaseName(util::text(databaseFile()));
    database.setConnectOptions(
        QStringLiteral("QSQLITE_BUSY_TIMEOUT=%1").arg(m_config.busyTimeout.count()));
    if (!database.open()) {
        return std::unexpected(sql::toError(database.lastError(), "open"));
    }
    const QString busy =
        QStringLiteral("PRAGMA busy_timeout = %1").arg(m_config.busyTimeout.count());
    for (const QString& pragma : {busy, QStringLiteral("PRAGMA foreign_keys = ON"),
                                  QStringLiteral("PRAGMA secure_delete = ON")}) {
        if (auto done = sql::run(database, pragma); !done) {
            return std::unexpected(std::move(done).error());
        }
    }
    // A damaged file fails here (SQLITE_NOTADB); it is never recreated. Switching a new file to
    // WAL while another connection opens it is refused as busy without SQLite's busy handler
    // (seen in the TSan run): retried within the busy timeout.
    const auto deadline = std::chrono::steady_clock::now() + m_config.busyTimeout;
    auto mode = sql::run(database, QStringLiteral("PRAGMA journal_mode = WAL"));
    while (!mode && mode.error().code == ErrorCode::StickerDbBusy &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        mode = sql::run(database, QStringLiteral("PRAGMA journal_mode = WAL"));
    }
    if (!mode) {
        return std::unexpected(std::move(mode).error());
    }
    if (!mode->next() || mode->value(0).toString().toLower() != QStringLiteral("wal")) {
        return std::unexpected(makeError(ErrorCode::StickerDbUnavailable, "WAL mode refused"));
    }
    // ADR-0344 ordering: a staged key must be on disk before the command is sent.
    if (auto full = sql::run(database, QStringLiteral("PRAGMA synchronous = FULL")); !full) {
        return std::unexpected(std::move(full).error());
    }
    return {};
}

Status Worker::createOrMigrate() {
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto hasMeta = sql::run(
        db(), QStringLiteral("SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'meta'"));
    if (!hasMeta) {
        return std::unexpected(std::move(hasMeta).error());
    }
    int version = 0;
    if (hasMeta->next()) {
        auto stored = meta("schema_version");
        if (!stored) {
            return std::unexpected(std::move(stored).error());
        }
        bool ok = false;
        version = stored->has_value() ? util::text(**stored).toInt(&ok) : 0;
        if (!ok || version < 1) {
            return std::unexpected(
                makeError(ErrorCode::StickerDbUnavailable, "meta.schema_version is missing"));
        }
    }
    if (version > currentSchemaVersion) {
        Error error = makeError(
            ErrorCode::StickerDbUnavailable,
            std::format("schema version {} is newer than {}", version, currentSchemaVersion));
        setText(error, ErrorText::Cause, "hwio::stickerdb",
                QT_TRANSLATE_NOOP("hwio::stickerdb",
                                  "The database was written by a newer HARDWARIO Monitor."));
        setText(error, ErrorText::Suggestion, "hwio::stickerdb",
                QT_TRANSLATE_NOOP("hwio::stickerdb", "Update HARDWARIO Monitor."));
        return std::unexpected(std::move(error));
    }
    // Forward-only migrations: step N brings the schema from version N to N + 1.
    if (version == 0) {
        const std::array<QString, 6> statements{
            QStringLiteral("CREATE TABLE meta (key TEXT PRIMARY KEY NOT NULL, "
                           "value TEXT NOT NULL) WITHOUT ROWID"),
            QStringLiteral(
                "CREATE TABLE sticker ("
                "serial INTEGER PRIMARY KEY NOT NULL CHECK (serial BETWEEN 1 AND 4294967295), "
                "name TEXT NOT NULL DEFAULT '', firmware TEXT NOT NULL DEFAULT '', "
                "config_version INTEGER, first_seen INTEGER, last_seen INTEGER, "
                "last_result TEXT NOT NULL DEFAULT '', last_result_at INTEGER, "
                "secret_key BLOB, previous_secret_key BLOB, vendor_key BLOB)"),
            QStringLiteral("CREATE TABLE tag (serial INTEGER NOT NULL REFERENCES sticker (serial) "
                           "ON DELETE CASCADE, tag TEXT NOT NULL COLLATE NOCASE, "
                           "PRIMARY KEY (serial, tag)) WITHOUT ROWID"),
            QStringLiteral("CREATE INDEX tag_by_tag ON tag (tag)"),
            QStringLiteral("CREATE TABLE log (id INTEGER PRIMARY KEY AUTOINCREMENT, "
                           "serial INTEGER NOT NULL REFERENCES sticker (serial) ON DELETE CASCADE, "
                           "at INTEGER NOT NULL, kind TEXT NOT NULL, base INTEGER NOT NULL "
                           "DEFAULT 0, changes_json TEXT NOT NULL, fw TEXT NOT NULL DEFAULT '', "
                           "config_version INTEGER)"),
            QStringLiteral("CREATE INDEX log_by_serial ON log (serial, id)"),
        };
        for (const QString& statement : statements) {
            if (auto done = sql::run(db(), statement); !done) {
                return std::unexpected(std::move(done).error());
            }
        }
        const std::string id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        if (auto done = setMeta("database_id", id); !done) {
            return done;
        }
        version = 1;
        if (auto done = setMeta("schema_version", std::to_string(version)); !done) {
            return done;
        }
    }
    auto id = meta("database_id");
    if (!id) {
        return std::unexpected(std::move(id).error());
    }
    if (!id->has_value() || (*id)->empty()) {
        return std::unexpected(
            makeError(ErrorCode::StickerDbUnavailable, "meta.database_id is missing"));
    }
    m_databaseId = **id;
    return tx->commit();
}

// ---- meta -------------------------------------------------------------------------------------

Result<std::optional<std::string>> Worker::meta(std::string_view key) {
    auto query =
        sql::run(db(), QStringLiteral("SELECT value FROM meta WHERE key = ?"), {util::text(key)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    if (!query->next()) {
        return std::optional<std::string>();
    }
    return std::optional<std::string>(query->value(0).toString().toStdString());
}

Status Worker::setMeta(std::string_view key, std::string_view value) {
    auto query = sql::run(db(),
                          QStringLiteral("INSERT INTO meta (key, value) VALUES (?, ?) "
                                         "ON CONFLICT (key) DO UPDATE SET value = excluded.value"),
                          {util::text(key), util::text(value)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    return {};
}

Status Worker::addKeysChanged(std::uint64_t count) {
    if (count == 0) {
        return {};
    }
    auto current = meta("keys_changed_since");
    if (!current) {
        return std::unexpected(std::move(current).error());
    }
    const std::uint64_t value =
        (current->has_value() ? util::text(**current).toULongLong() : 0) + count;
    return setMeta("keys_changed_since", std::to_string(value));
}

// ---- master key (ADR-0464) --------------------------------------------------------------------

Error Worker::lock(std::string detail) {
    Error error = makeError(ErrorCode::StickerDbKeyUnavailable, std::move(detail));
    m_lockError = error;
    m_master.reset();
    return error;
}

void Worker::forgetKeychainEntry() {
    if (m_config.keychain == nullptr) {
        return;
    }
    if (auto removed = m_config.keychain->remove(keychainEntry()); !removed) {
        qCWarning(log::lcSticker).noquote()
            << "Saved STICKERs: the keychain entry could not be removed:"
            << util::text(keychainFailureName(removed.error().failure));
    }
}

Worker::Placed Worker::placeInKeychain(const crypto::Aes256Key& key) {
    auto written = m_config.keychain->write(keychainEntry(), key);
    if (!written) {
        if (written.error().failure == KeychainFailure::NoBackend) {
            return Placed::NoKeychain;
        }
        const Error error =
            lock(std::format("the keychain refused the new master key ({}: {})",
                             keychainFailureName(written.error().failure), written.error().detail));
        qCWarning(log::lcSticker).noquote()
            << "Saved STICKERs: no master key:" << util::text(error.detail);
        return Placed::Failed;
    }
    auto readBack = m_config.keychain->read(keychainEntry());
    if (!readBack || !readBack->equals(key)) {
        forgetKeychainEntry();
        const Error error = lock(std::format(
            "the keychain entry could not be read back ({})",
            readBack ? "different value" : keychainFailureName(readBack.error().failure)));
        qCWarning(log::lcSticker).noquote()
            << "Saved STICKERs: no master key:" << util::text(error.detail);
        return Placed::Failed;
    }
    return Placed::Keychain;
}

std::optional<crypto::Aes256Key> Worker::keyForFile(crypto::Aes256Key fresh) {
    // An existing key file is reused, never replaced (it may protect a database restored from a
    // copy); an unreadable one stops the set-up.
    if (QFile::exists(util::text(keyFile()))) {
        auto existing = readKeyFile(keyFile());
        if (!existing) {
            m_lockError =
                makeError(ErrorCode::StickerDbKeyUnavailable,
                          "master.key exists but cannot be read: " + existing.error().detail);
            return std::nullopt;
        }
        return std::move(*existing);
    }
    if (auto written = writeKeyFile(keyFile(), fresh); !written) {
        m_lockError = makeError(ErrorCode::StickerDbKeyUnavailable,
                                "master.key cannot be written: " + written.error().detail);
        return std::nullopt;
    }
    return fresh;
}

Status Worker::recordMasterKey(sql::Transaction& tx, crypto::Aes256Key key,
                               const std::string& source) {
    auto check = makeCheckValue(key, m_databaseId);
    Status done = check ? setMeta("key_source", source) : Status(std::unexpected(check.error()));
    if (done) {
        done = setMeta("key_check", *check);
    }
    if (done) {
        done = tx.commit();
    }
    if (!done) {
        if (source == "keychain") {
            forgetKeychainEntry();
        }
        return done;
    }
    qCInfo(log::lcSticker).noquote()
        << "Saved STICKERs: master key created in the" << util::text(source);
    m_master = std::move(key);
    m_lockError.reset();
    return {};
}

Status Worker::setUpMasterKey() {
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto source = meta("key_source");
    if (!source) {
        return std::unexpected(std::move(source).error());
    }
    if (source->has_value()) {
        return tx->commit(); // set up already (also by another process)
    }
    // A master key exists only once per database: it is created here, inside the write lock, and
    // only while no key source is recorded (D5, ADR-0464).
    if (auto library = crypto::CryptoLibrary::instance(); !library) {
        qCWarning(log::lcSticker) << "Saved STICKERs: no master key yet (libcrypto missing)";
        return tx->commit();
    }
    crypto::Aes256Key key = crypto::Aes256Key::random();
    const Placed placed = m_config.keychain == nullptr ? Placed::NoKeychain : placeInKeychain(key);
    if (placed == Placed::Failed) {
        return tx->commit();
    }
    if (placed == Placed::Keychain) {
        return recordMasterKey(*tx, std::move(key), "keychain");
    }
    auto fileKey = keyForFile(std::move(key));
    if (!fileKey) {
        return tx->commit();
    }
    return recordMasterKey(*tx, std::move(*fileKey), "file");
}

Result<const crypto::Aes256Key*> Worker::masterKey() {
    if (m_master) {
        return &*m_master;
    }
    if (m_lockError) {
        return std::unexpected(*m_lockError);
    }
    if (auto library = crypto::CryptoLibrary::instance(); !library) {
        return std::unexpected(std::move(library).error()); // not remembered
    }
    auto source = meta("key_source");
    if (!source) {
        return std::unexpected(std::move(source).error());
    }
    if (!source->has_value()) {
        // No key was ever stored: the set-up of open() did not succeed; try it once more.
        if (auto done = setUpMasterKey(); !done) {
            return std::unexpected(std::move(done).error());
        }
        if (m_master) {
            return &*m_master;
        }
        return std::unexpected(m_lockError.value_or(lock("no master key")));
    }
    auto check = meta("key_check");
    if (!check) {
        return std::unexpected(std::move(check).error());
    }
    if (!check->has_value()) {
        return std::unexpected(lock("meta.key_check is missing"));
    }
    std::optional<crypto::Aes256Key> key;
    if (**source == "keychain") {
        if (m_config.keychain == nullptr) {
            return std::unexpected(lock("no keychain in this process"));
        }
        auto read = m_config.keychain->read(keychainEntry());
        if (!read) {
            return std::unexpected(
                lock(std::format("keychain entry: {} ({})",
                                 keychainFailureName(read.error().failure), read.error().detail)));
        }
        key = std::move(*read);
    } else if (**source == "file") {
        auto read = readKeyFile(keyFile());
        if (!read) {
            return std::unexpected(lock("master.key: " + read.error().detail));
        }
        key = std::move(*read);
    } else {
        return std::unexpected(lock("unknown key source " + **source));
    }
    if (!verifyCheckValue(*key, m_databaseId, **check)) {
        // Never a second master key (ADR-0464): the database stays locked.
        return std::unexpected(lock("the master key does not match the check value"));
    }
    m_master = std::move(key);
    if (**source == "keychain" && QFile::exists(util::text(keyFile()))) {
        // E.g. left over by protectWithKeychain() stopped before deleting it; never deleted here.
        qCWarning(log::lcSticker)
            << "Saved STICKERs: master.key is present although the keys are in the keychain";
    }
    return &*m_master;
}

Status Worker::unlockKeys() {
    m_lockError.reset();
    m_master.reset();
    auto key = masterKey();
    if (!key) {
        return std::unexpected(std::move(key).error());
    }
    return {};
}

Status Worker::writeNewKeychainKey(const crypto::Aes256Key& key) {
    const auto failed = [this](std::string_view what, const KeychainError& error) {
        forgetKeychainEntry();
        return std::unexpected(makeError(
            ErrorCode::StickerDbKeyUnavailable,
            std::format("{} ({}: {})", what, keychainFailureName(error.failure), error.detail)));
    };
    if (auto written = m_config.keychain->write(keychainEntry(), key); !written) {
        return failed("keychain write", written.error());
    }
    auto readBack = m_config.keychain->read(keychainEntry());
    if (!readBack) {
        return failed("keychain read back", readBack.error());
    }
    if (!readBack->equals(key)) {
        return failed("keychain read back", KeychainError{.failure = KeychainFailure::Other,
                                                          .detail = "different value"});
    }
    return {};
}

Status Worker::reencryptAll(const crypto::Aes256Key& from, const crypto::Aes256Key& to) {
    auto rows = sql::run(db(), QStringLiteral("SELECT serial, secret_key, previous_secret_key, "
                                              "vendor_key FROM sticker WHERE secret_key IS NOT "
                                              "NULL OR previous_secret_key IS NOT NULL OR "
                                              "vendor_key IS NOT NULL"));
    if (!rows) {
        return std::unexpected(std::move(rows).error());
    }
    struct Stored {
        std::uint32_t serial = 0;
        std::string_view column;
        std::vector<std::byte> value;
    };
    constexpr std::array<std::string_view, 3> columns{colSecret, colPrevious, colVendor};
    std::vector<Stored> stored;
    while (rows->next()) {
        const auto serial = static_cast<std::uint32_t>(rows->value(0).toLongLong());
        for (std::size_t i = 0; i < columns.size(); ++i) {
            if (auto value = fromBlob(rows->value(static_cast<int>(i + 1)))) {
                stored.push_back(
                    Stored{.serial = serial, .column = columns.at(i), .value = std::move(*value)});
            }
        }
    }
    for (const Stored& item : stored) {
        auto plain = openKey(from, m_databaseId, item.serial, item.column, item.value);
        if (!plain) {
            return std::unexpected(std::move(plain).error());
        }
        auto sealed = sealKey(to, m_databaseId, item.serial, item.column, *plain);
        if (!sealed) {
            return std::unexpected(std::move(sealed).error());
        }
        auto updated = sql::run(db(),
                                QStringLiteral("UPDATE sticker SET %1 = ? WHERE serial = ?")
                                    .arg(util::text(item.column)),
                                {toBlob(*sealed), static_cast<qlonglong>(item.serial)});
        if (!updated) {
            return std::unexpected(std::move(updated).error());
        }
    }
    return {};
}

Status Worker::protectWithKeychain() {
    auto source = meta("key_source");
    if (!source) {
        return std::unexpected(std::move(source).error());
    }
    if (!source->has_value() || **source != "file") {
        return std::unexpected(util::invalidArgument(
            QT_TRANSLATE_NOOP("hwio::stickerdb",
                              "The saved STICKER keys are not protected by a key file."),
            {}));
    }
    auto oldKey = masterKey();
    if (!oldKey) {
        return std::unexpected(std::move(oldKey).error());
    }
    if (m_config.keychain == nullptr) {
        return std::unexpected(
            makeError(ErrorCode::StickerDbKeyUnavailable, "no keychain in this process"));
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    crypto::Aes256Key newKey = crypto::Aes256Key::random();
    if (auto done = writeNewKeychainKey(newKey); !done) {
        return done;
    }
    // Every stored key is re-encrypted in this transaction.
    auto check = makeCheckValue(newKey, m_databaseId);
    Status done = check ? reencryptAll(**oldKey, newKey) : Status(std::unexpected(check.error()));
    if (done) {
        done = setMeta("key_source", "keychain");
    }
    if (done) {
        done = setMeta("key_check", *check);
    }
    if (done) {
        done = tx->commit();
    }
    if (!done) {
        forgetKeychainEntry();
        return done;
    }
    m_master = std::move(newKey);
    m_lockError.reset();
    if (!QFile::remove(util::text(keyFile()))) {
        qCWarning(log::lcSticker) << "Saved STICKERs: master.key could not be removed";
    }
    qCInfo(log::lcSticker) << "Saved STICKERs: keys moved to the system keychain";
    return {};
}

// ---- rows -------------------------------------------------------------------------------------

Result<std::size_t> Worker::stickerCount() {
    auto query = sql::run(db(), QStringLiteral("SELECT COUNT(*) FROM sticker"));
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    query->next();
    return static_cast<std::size_t>(query->value(0).toLongLong());
}

Result<bool> Worker::exists(std::uint32_t serial) {
    auto query = sql::run(db(), QStringLiteral("SELECT 1 FROM sticker WHERE serial = ?"),
                          {static_cast<qlonglong>(serial)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    return query->next();
}

Status Worker::insertRow(std::uint32_t serial, std::string_view name, BoundCheck check) {
    if (check == BoundCheck::Count) {
        auto count = stickerCount();
        if (!count) {
            return std::unexpected(std::move(count).error());
        }
        if (*count >= maxStickers) {
            return std::unexpected(databaseFull());
        }
    }
    auto query = sql::run(db(), QStringLiteral("INSERT INTO sticker (serial, name) VALUES (?, ?)"),
                          {static_cast<qlonglong>(serial), util::text(name)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    return {};
}

Result<std::vector<std::string>> Worker::tagsOf(std::uint32_t serial) {
    auto query = sql::run(db(), QStringLiteral("SELECT tag FROM tag WHERE serial = ?"),
                          {static_cast<qlonglong>(serial)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    std::vector<std::string> tags;
    while (query->next()) {
        tags.push_back(query->value(0).toString().toStdString());
    }
    return text::normalizeTags(tags);
}

Status Worker::replaceTags(std::uint32_t serial, const std::vector<std::string>& tags) {
    if (auto done = sql::run(db(), QStringLiteral("DELETE FROM tag WHERE serial = ?"),
                             {static_cast<qlonglong>(serial)});
        !done) {
        return std::unexpected(std::move(done).error());
    }
    for (const std::string& tag : tags) {
        if (auto done =
                sql::run(db(), QStringLiteral("INSERT INTO tag (serial, tag) VALUES (?, ?)"),
                         {static_cast<qlonglong>(serial), util::text(tag)});
            !done) {
            return std::unexpected(std::move(done).error());
        }
    }
    return {};
}

Result<DatabaseInfo> Worker::info() {
    DatabaseInfo out;
    out.databaseId = m_databaseId;
    out.schemaVersion = currentSchemaVersion;
    auto counts = sql::run(db(), QStringLiteral("SELECT COUNT(*), COALESCE(SUM(secret_key IS NOT "
                                                "NULL), 0) FROM sticker"));
    if (!counts) {
        return std::unexpected(std::move(counts).error());
    }
    counts->next();
    out.stickers = static_cast<std::size_t>(counts->value(0).toLongLong());
    out.withKey = static_cast<std::size_t>(counts->value(1).toLongLong());
    auto source = meta("key_source");
    if (!source) {
        return std::unexpected(std::move(source).error());
    }
    if (source->has_value() && **source == "keychain") {
        out.keySource = KeySource::Keychain;
    } else if (source->has_value() && **source == "file") {
        out.keySource = KeySource::File;
    }
    if (m_master) {
        out.keyAccess = KeyAccess::Unlocked;
    } else if (m_lockError) {
        out.keyAccess = KeyAccess::Locked;
    }
    auto exported = meta("last_export_with_keys");
    if (!exported) {
        return std::unexpected(std::move(exported).error());
    }
    if (exported->has_value()) {
        out.lastExportWithKeys = fromMs(util::text(**exported).toLongLong());
    }
    auto changed = meta("keys_changed_since");
    if (!changed) {
        return std::unexpected(std::move(changed).error());
    }
    if (changed->has_value()) {
        out.keysChangedSinceExport = util::text(**changed).toULongLong();
    }
    return out;
}

Status Worker::checkWritable() {
    auto tx = sql::Transaction::begin(db()); // the write lock; rolled back by its destructor
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto query = sql::run(
        db(), QStringLiteral("UPDATE meta SET value = value WHERE key = 'schema_version'"));
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    return {};
}

Result<std::vector<StickerSummary>> Worker::list(const ListQuery& query) {
    return select(query, std::nullopt);
}

Result<std::vector<StickerSummary>> Worker::select(const ListQuery& query,
                                                   std::optional<std::uint32_t> serial) {
    QString where;
    std::vector<QVariant> values;
    if (serial) {
        where += QStringLiteral(" AND s.serial = ?");
        values.emplace_back(static_cast<qlonglong>(*serial));
    }
    if (!query.text.empty()) {
        QString pattern = util::text(query.text);
        pattern.replace(QLatin1Char('\\'), QStringLiteral("\\\\"))
            .replace(QLatin1Char('%'), QStringLiteral("\\%"))
            .replace(QLatin1Char('_'), QStringLiteral("\\_"));
        pattern = QLatin1Char('%') + pattern + QLatin1Char('%');
        where += QStringLiteral(
            " AND (s.name LIKE ? ESCAPE '\\' OR CAST(s.serial AS TEXT) LIKE ? ESCAPE '\\' OR "
            "EXISTS (SELECT 1 FROM tag t WHERE t.serial = s.serial AND t.tag LIKE ? ESCAPE '\\'))");
        values.insert(values.end(), {pattern, pattern, pattern});
    }
    if (!query.tag.empty()) {
        where += QStringLiteral(
            " AND EXISTS (SELECT 1 FROM tag t WHERE t.serial = s.serial AND t.tag = ?)");
        values.emplace_back(util::text(query.tag));
    }
    QSqlQuery rows(db());
    rows.setForwardOnly(true);
    if (!rows.prepare(
            QStringLiteral(
                "SELECT s.serial, s.name, s.firmware, s.config_version, s.first_seen, s.last_seen, "
                "s.last_result, s.last_result_at, s.secret_key IS NOT NULL, "
                "s.previous_secret_key IS NOT NULL, s.vendor_key IS NOT NULL "
                "FROM sticker s WHERE 1 = 1%1 ORDER BY s.serial LIMIT %2")
                .arg(where)
                .arg(maxStickers))) {
        return std::unexpected(sql::toError(rows.lastError(), "list"));
    }
    for (const QVariant& value : values) {
        rows.addBindValue(value);
    }
    if (!rows.exec()) {
        return std::unexpected(sql::toError(rows.lastError(), "list"));
    }
    std::vector<StickerSummary> out;
    std::map<std::uint32_t, std::size_t> index;
    while (rows.next()) {
        StickerSummary s;
        s.serial = static_cast<std::uint32_t>(rows.value(0).toLongLong());
        s.name = rows.value(1).toString().toStdString();
        s.firmware = rows.value(2).toString().toStdString();
        s.configVersion = optionalUint(rows.value(3));
        if (!rows.value(4).isNull()) {
            s.firstSeen = fromMs(rows.value(4).toLongLong());
        }
        if (!rows.value(5).isNull()) {
            s.lastSeen = fromMs(rows.value(5).toLongLong());
        }
        s.lastResult = rows.value(6).toString().toStdString();
        if (!rows.value(7).isNull()) {
            s.lastResultAt = fromMs(rows.value(7).toLongLong());
        }
        s.keyState = keyStateOf(rows.value(8).toBool(), rows.value(9).toBool());
        s.hasVendorKey = rows.value(10).toBool();
        index.emplace(s.serial, out.size());
        out.push_back(std::move(s));
    }
    auto tags = serial
                    ? sql::run(db(), QStringLiteral("SELECT serial, tag FROM tag WHERE serial = ?"),
                               {static_cast<qlonglong>(*serial)})
                    : sql::run(db(), QStringLiteral("SELECT serial, tag FROM tag"));
    if (!tags) {
        return std::unexpected(std::move(tags).error());
    }
    while (tags->next()) {
        const auto it = index.find(static_cast<std::uint32_t>(tags->value(0).toLongLong()));
        if (it != index.end()) {
            out[it->second].tags.push_back(tags->value(1).toString().toStdString());
        }
    }
    for (StickerSummary& s : out) {
        s.tags = text::normalizeTags(s.tags);
    }
    return out;
}

Result<std::optional<StickerSummary>> Worker::find(std::uint32_t serial) {
    auto one = select({}, serial);
    if (!one) {
        return std::unexpected(std::move(one).error());
    }
    if (one->empty()) {
        return std::optional<StickerSummary>();
    }
    return std::optional<StickerSummary>(std::move(one->front()));
}

Status Worker::add(const NewSticker& sticker) {
    if (sticker.serial == 0) {
        return std::unexpected(invalidSerial());
    }
    const auto name = text::normalizeName(sticker.name);
    if (!name) {
        return std::unexpected(invalidName());
    }
    const auto tags = text::normalizeTags(sticker.tags);
    if (tags.size() > maxTagsPerSticker) {
        return std::unexpected(tooManyTags());
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto present = exists(sticker.serial);
    if (!present) {
        return std::unexpected(std::move(present).error());
    }
    if (*present) {
        return std::unexpected(util::invalidArgument(
            QT_TRANSLATE_NOOP("hwio::stickerdb", "STICKER %1 is saved already."),
            {sticker.serial}));
    }
    if (auto done = insertRow(sticker.serial, *name); !done) {
        return done;
    }
    if (auto done = replaceTags(sticker.serial, tags); !done) {
        return done;
    }
    return tx->commit();
}

Status Worker::rename(std::uint32_t serial, std::string_view name) {
    const auto normalized = text::normalizeName(name);
    if (!normalized) {
        return std::unexpected(invalidName());
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto query = sql::run(db(), QStringLiteral("UPDATE sticker SET name = ? WHERE serial = ?"),
                          {util::text(*normalized), static_cast<qlonglong>(serial)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    if (query->numRowsAffected() == 0) {
        return std::unexpected(unknownDevice(serial));
    }
    return tx->commit();
}

Status Worker::setTags(std::uint32_t serial, const std::vector<std::string>& tags) {
    const auto normalized = text::normalizeTags(tags);
    if (normalized.size() > maxTagsPerSticker) {
        return std::unexpected(tooManyTags());
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto present = exists(serial);
    if (!present) {
        return std::unexpected(std::move(present).error());
    }
    if (!*present) {
        return std::unexpected(unknownDevice(serial));
    }
    if (auto done = replaceTags(serial, normalized); !done) {
        return done;
    }
    return tx->commit();
}

Result<std::size_t> Worker::remove(const std::vector<std::uint32_t>& serials) {
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    std::size_t removed = 0;
    for (const std::uint32_t serial : serials) {
        auto query = sql::run(db(), QStringLiteral("DELETE FROM sticker WHERE serial = ?"),
                              {static_cast<qlonglong>(serial)});
        if (!query) {
            return std::unexpected(std::move(query).error());
        }
        removed += static_cast<std::size_t>(std::max(0, query->numRowsAffected()));
    }
    if (auto committed = tx->commit(); !committed) {
        return std::unexpected(std::move(committed).error());
    }
    return removed;
}

// ---- change log (ADR-0466) --------------------------------------------------------------------

Result<std::vector<LogEntry>> Worker::changeLog(std::uint32_t serial) {
    auto query = sql::run(db(),
                          QStringLiteral("SELECT id, at, kind, base, changes_json, fw, "
                                         "config_version FROM log WHERE serial = ? ORDER BY id"),
                          {static_cast<qlonglong>(serial)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    std::vector<LogEntry> out;
    while (query->next()) {
        LogEntry entry;
        entry.id = query->value(0).toLongLong();
        entry.at = fromMs(query->value(1).toLongLong());
        entry.kind = query->value(2).toString().toStdString();
        entry.base = query->value(3).toBool();
        entry.changesJson = query->value(4).toString().toStdString();
        entry.firmware = query->value(5).toString().toStdString();
        entry.configVersion = optionalUint(query->value(6));
        out.push_back(std::move(entry));
    }
    return out;
}

Status Worker::appendLog(std::uint32_t serial, std::string_view kind,
                         const std::optional<changelog::Settings>& settings,
                         const std::string& firmware, std::optional<std::uint32_t> configVersion) {
    auto entries = changeLog(serial);
    if (!entries) {
        return std::unexpected(std::move(entries).error());
    }
    std::vector<std::string> jsons;
    jsons.reserve(entries->size());
    for (const LogEntry& entry : *entries) {
        jsons.push_back(entry.changesJson);
    }
    const changelog::Settings current = changelog::accumulate(jsons);
    std::string changesJson = "{}";
    bool base = false;
    bool configChanged = false;
    if (settings) {
        changelog::Settings next = current;
        for (const auto& [key, value] : changelog::scrub(*settings)) {
            next.insert_or_assign(key, value);
        }
        const changelog::Settings delta = changelog::changed(current, next);
        if (current.empty() && !next.empty()) {
            base = true;
            configChanged = true;
            changesJson = changelog::toJson(next);
        } else if (!delta.empty()) {
            configChanged = true;
            changesJson = changelog::toJson(delta);
        }
    }
    const bool identityChanged = entries->empty() || entries->back().firmware != firmware ||
                                 entries->back().configVersion != configVersion;
    if (!configChanged && !identityChanged) {
        return {};
    }
    if (changesJson.size() > maxChangesJsonSize) {
        qCWarning(log::lcSticker) << "Saved STICKERs: change-log entry over 16 KiB not stored";
        return {};
    }
    auto inserted = sql::run(
        db(),
        QStringLiteral("INSERT INTO log (serial, at, kind, base, changes_json, fw, config_version) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?)"),
        {static_cast<qlonglong>(serial), toMs(now()), util::text(kind), base ? 1 : 0,
         util::text(changesJson), util::text(firmware), toVariant(configVersion)});
    if (!inserted) {
        return std::unexpected(std::move(inserted).error());
    }
    return pruneLog(serial);
}

Status Worker::pruneLog(std::uint32_t serial) {
    auto entries = changeLog(serial);
    if (!entries) {
        return std::unexpected(std::move(entries).error());
    }
    const std::size_t count = entries->size();
    std::size_t keepFrom = 0;
    if (const int days = retentionDays(m_config.retention); days > 0) {
        const TimePoint cutoff = now() - std::chrono::days(days);
        while (keepFrom < count && (*entries)[keepFrom].at < cutoff) {
            ++keepFrom;
        }
    }
    if (count - keepFrom > maxLogEntriesPerSticker) {
        keepFrom = count - maxLogEntriesPerSticker;
    }
    if (keepFrom == 0) {
        return {};
    }
    std::vector<std::string> jsons;
    for (const LogEntry& entry : *entries) {
        jsons.push_back(entry.changesJson);
    }
    if (keepFrom == count) {
        return rebaseWholeLog(serial, *entries, jsons);
    }
    // The oldest surviving entry becomes the base: the settings accumulated up to it.
    const LogEntry& first = (*entries)[keepFrom];
    const changelog::Settings upTo = changelog::accumulate(std::span(jsons).first(keepFrom + 1));
    auto deleted = sql::run(
        db(), QStringLiteral("DELETE FROM log WHERE serial = ? AND id <= ?"),
        {static_cast<qlonglong>(serial), static_cast<qlonglong>((*entries)[keepFrom - 1].id)});
    if (!deleted) {
        return std::unexpected(std::move(deleted).error());
    }
    if (!upTo.empty()) {
        const std::string json = changelog::toJson(upTo);
        if (json.size() <= maxChangesJsonSize) {
            auto updated = sql::run(
                db(), QStringLiteral("UPDATE log SET base = 1, changes_json = ? WHERE id = ?"),
                {util::text(json), static_cast<qlonglong>(first.id)});
            if (!updated) {
                return std::unexpected(std::move(updated).error());
            }
        }
    }
    return {};
}

Status Worker::rebaseWholeLog(std::uint32_t serial, const std::vector<LogEntry>& entries,
                              const std::vector<std::string>& jsons) {
    // The configuration is kept as one base entry at the time of the last entry (the Manager's
    // pruneLog).
    const LogEntry& last = entries.back();
    const changelog::Settings all = changelog::accumulate(jsons);
    auto deleted = sql::run(db(), QStringLiteral("DELETE FROM log WHERE serial = ? AND id <= ?"),
                            {static_cast<qlonglong>(serial), static_cast<qlonglong>(last.id)});
    if (!deleted) {
        return std::unexpected(std::move(deleted).error());
    }
    const std::string json = changelog::toJson(all);
    if (all.empty() || json.size() > maxChangesJsonSize) {
        return {};
    }
    auto inserted =
        sql::run(db(),
                 QStringLiteral("INSERT INTO log (serial, at, kind, base, changes_json, "
                                "fw, config_version) VALUES (?, ?, ?, 1, ?, ?, ?)"),
                 {static_cast<qlonglong>(serial), toMs(last.at), util::text(last.kind),
                  util::text(json), util::text(last.firmware), toVariant(last.configVersion)});
    if (!inserted) {
        return std::unexpected(std::move(inserted).error());
    }
    return {};
}

Status Worker::pruneAllLogs() {
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto serials = sql::run(db(), QStringLiteral("SELECT DISTINCT serial FROM log"));
    if (!serials) {
        return std::unexpected(std::move(serials).error());
    }
    std::vector<std::uint32_t> all;
    while (serials->next()) {
        all.push_back(static_cast<std::uint32_t>(serials->value(0).toLongLong()));
    }
    for (const std::uint32_t serial : all) {
        if (auto done = pruneLog(serial); !done) {
            return done;
        }
    }
    return tx->commit();
}

Status Worker::setRetention(Retention retention) {
    m_config.retention = retention;
    return pruneAllLogs();
}

Status Worker::recordRead(std::uint32_t serial, const sticker::proto::BasicInfo& info,
                          const std::optional<sticker::proto::ConfigValues>& config) {
    if (serial == 0) {
        return std::unexpected(invalidSerial());
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto present = exists(serial);
    if (!present) {
        return std::unexpected(std::move(present).error());
    }
    if (!*present) {
        if (auto done = insertRow(serial, {}); !done) {
            return done;
        }
    }
    const std::string firmware = firmwareText(info);
    const qlonglong at = toMs(now());
    auto updated = sql::run(
        db(),
        QStringLiteral("UPDATE sticker SET firmware = ?, config_version = ?, "
                       "first_seen = COALESCE(first_seen, ?), last_seen = ? WHERE serial = ?"),
        {util::text(firmware), static_cast<qlonglong>(info.configVersion), at, at,
         static_cast<qlonglong>(serial)});
    if (!updated) {
        return std::unexpected(std::move(updated).error());
    }
    std::optional<changelog::Settings> settings;
    if (config) {
        settings = changelog::fromConfig(*config);
    }
    if (auto done = appendLog(serial, "read", settings, firmware, info.configVersion); !done) {
        return done;
    }
    return tx->commit();
}

Status Worker::recordResult(std::uint32_t serial, std::string_view resultId,
                            const std::optional<sticker::proto::ConfigValues>& written) {
    if (serial == 0) {
        return std::unexpected(invalidSerial());
    }
    if (!text::isValidResultId(resultId)) {
        return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "result id"));
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto present = exists(serial);
    if (!present) {
        return std::unexpected(std::move(present).error());
    }
    if (!*present) {
        if (auto done = insertRow(serial, {}); !done) {
            return done;
        }
    }
    auto updated = sql::run(
        db(),
        QStringLiteral("UPDATE sticker SET last_result = ?, last_result_at = ? WHERE serial = ?"),
        {util::text(resultId), toMs(now()), static_cast<qlonglong>(serial)});
    if (!updated) {
        return std::unexpected(std::move(updated).error());
    }
    if (written && !written->empty()) {
        auto row = sql::run(
            db(), QStringLiteral("SELECT firmware, config_version FROM sticker WHERE serial = ?"),
            {static_cast<qlonglong>(serial)});
        if (!row) {
            return std::unexpected(std::move(row).error());
        }
        row->next();
        const std::string firmware = row->value(0).toString().toStdString();
        const std::optional<std::uint32_t> configVersion = optionalUint(row->value(1));
        if (auto done = appendLog(serial, "write", changelog::fromConfig(*written), firmware,
                                  configVersion);
            !done) {
            return done;
        }
    }
    return tx->commit();
}

// ---- keys -------------------------------------------------------------------------------------

Status Worker::storeKey(std::uint32_t serial, std::string_view column,
                        const crypto::SecretKey* key) {
    QVariant value;
    if (key != nullptr) {
        auto master = masterKey();
        if (!master) {
            return std::unexpected(std::move(master).error());
        }
        auto sealed = sealKey(**master, m_databaseId, serial, column, *key);
        if (!sealed) {
            return std::unexpected(std::move(sealed).error());
        }
        value = toBlob(*sealed);
    } else {
        value = QVariant(QMetaType::fromType<QByteArray>());
    }
    auto updated = sql::run(
        db(), QStringLiteral("UPDATE sticker SET %1 = ? WHERE serial = ?").arg(util::text(column)),
        {value, static_cast<qlonglong>(serial)});
    if (!updated) {
        return std::unexpected(std::move(updated).error());
    }
    return {};
}

Result<std::optional<crypto::SecretKey>>
Worker::loadKey(std::uint32_t serial, std::string_view column,
                const std::optional<std::vector<std::byte>>& stored) {
    if (!stored) {
        return std::optional<crypto::SecretKey>();
    }
    auto master = masterKey();
    if (!master) {
        return std::unexpected(std::move(master).error());
    }
    auto key = openKey(**master, m_databaseId, serial, column, *stored);
    if (!key) {
        return std::unexpected(std::move(key).error());
    }
    return std::optional<crypto::SecretKey>(std::move(*key));
}

Result<std::optional<sticker::DeviceKeys>> Worker::findKeys(std::uint32_t serial) {
    auto row = util::readKeyRow(db(), serial);
    if (!row) {
        return std::unexpected(std::move(row).error());
    }
    if (!row->exists) {
        return std::optional<sticker::DeviceKeys>();
    }
    sticker::DeviceKeys keys;
    keys.serial = serial;
    keys.name = row->name;
    auto tags = tagsOf(serial);
    if (!tags) {
        return std::unexpected(std::move(tags).error());
    }
    keys.tags = std::move(*tags);
    auto secret = loadKey(serial, colSecret, row->secretKey);
    if (!secret) {
        return std::unexpected(std::move(secret).error());
    }
    keys.secretKey = std::move(*secret);
    auto previous = loadKey(serial, colPrevious, row->previousSecretKey);
    if (!previous) {
        return std::unexpected(std::move(previous).error());
    }
    keys.previousSecretKey = std::move(*previous);
    auto vendor = loadKey(serial, colVendor, row->vendorKey);
    if (!vendor) {
        return std::unexpected(std::move(vendor).error());
    }
    keys.vendorKey = std::move(*vendor);
    return std::optional<sticker::DeviceKeys>(std::move(keys));
}

Status Worker::setKeys(std::uint32_t serial, const std::optional<crypto::SecretKey>& secretKey,
                       const std::optional<crypto::SecretKey>& vendorKey) {
    if (serial == 0) {
        return std::unexpected(invalidSerial());
    }
    if (secretKey && secretKey->isZero()) {
        return std::unexpected(util::invalidArgument(
            QT_TRANSLATE_NOOP("hwio::stickerdb",
                              "An all-zero secret key is the unset default and cannot be saved."),
            {}));
    }
    if (!secretKey && !vendorKey) {
        return {};
    }
    if (auto master = masterKey(); !master) {
        return std::unexpected(std::move(master).error());
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto row = util::readKeyRow(db(), serial);
    if (!row) {
        return std::unexpected(std::move(row).error());
    }
    if (!row->exists) {
        if (auto done = insertRow(serial, {}); !done) {
            return done;
        }
    }
    std::uint64_t changed = 0;
    const auto apply = [&](std::string_view column, const std::optional<crypto::SecretKey>& next,
                           const std::optional<std::vector<std::byte>>& stored) -> Status {
        if (!next) {
            return {};
        }
        auto current = loadKey(serial, column, stored);
        if (!current) {
            return std::unexpected(std::move(current).error());
        }
        if (*current && (*current)->equals(*next)) {
            return {};
        }
        ++changed;
        return storeKey(serial, column, &*next);
    };
    if (auto done = apply(colSecret, secretKey, row->secretKey); !done) {
        return done;
    }
    if (auto done = apply(colVendor, vendorKey, row->vendorKey); !done) {
        return done;
    }
    if (auto done = addKeysChanged(changed); !done) {
        return done;
    }
    return tx->commit();
}

Error Worker::keyWriteError(Error error) {
    if (error.code != ErrorCode::StickerDbUnavailable) {
        return error; // busy, key_unavailable, unknown device, a staged change: as they are
    }
    Error out = makeError(ErrorCode::StickerKeysWriteFailed, std::move(error.detail));
    setText(
        out, ErrorText::Message, "hwio::stickerdb",
        QT_TRANSLATE_NOOP("hwio::stickerdb",
                          "The new key could not be saved, so nothing was sent to the STICKER."));
    setText(out, ErrorText::Cause, "hwio::stickerdb",
            QT_TRANSLATE_NOOP("hwio::stickerdb",
                              "The database of saved STICKERs could not be written."));
    setText(out, ErrorText::Suggestion, "hwio::stickerdb",
            QT_TRANSLATE_NOOP("hwio::stickerdb", "Run checks (Doctor) and try again."));
    return out;
}

Status Worker::stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next) {
    const auto run = [&]() -> Status {
        if (next.isZero()) {
            return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "all-zero key"));
        }
        if (auto master = masterKey(); !master) {
            return std::unexpected(std::move(master).error());
        }
        auto tx = sql::Transaction::begin(db());
        if (!tx) {
            return std::unexpected(std::move(tx).error());
        }
        auto row = util::readKeyRow(db(), serial);
        if (!row) {
            return std::unexpected(std::move(row).error());
        }
        if (!row->exists) {
            return std::unexpected(unknownDevice(serial));
        }
        if (row->previousSecretKey) {
            return std::unexpected(util::invalidArgument(
                QT_TRANSLATE_NOOP("hwio::stickerdb",
                                  "A key change of STICKER %1 is not finished: its previous secret "
                                  "key is still saved. Read the device first."),
                {serial}));
        }
        auto current = loadKey(serial, colSecret, row->secretKey);
        if (!current) {
            return std::unexpected(std::move(current).error());
        }
        if (*current) {
            if (auto done = storeKey(serial, colPrevious, &**current); !done) {
                return done;
            }
        }
        if (auto done = storeKey(serial, colSecret, &next); !done) {
            return done;
        }
        if (auto done = addKeysChanged(1); !done) {
            return done;
        }
        return tx->commit();
    };
    Status done = run();
    if (!done) {
        return std::unexpected(keyWriteError(std::move(done).error()));
    }
    return {};
}

Status Worker::commitNewSecret(std::uint32_t serial) {
    const auto run = [&]() -> Status {
        auto tx = sql::Transaction::begin(db());
        if (!tx) {
            return std::unexpected(std::move(tx).error());
        }
        auto row = util::readKeyRow(db(), serial);
        if (!row) {
            return std::unexpected(std::move(row).error());
        }
        if (!row->exists) {
            return std::unexpected(unknownDevice(serial));
        }
        if (!row->previousSecretKey) {
            return tx->commit(); // nothing staged
        }
        if (auto done = storeKey(serial, colPrevious, nullptr); !done) {
            return done;
        }
        return tx->commit();
    };
    Status done = run();
    if (!done) {
        return std::unexpected(keyWriteError(std::move(done).error()));
    }
    return {};
}

Status Worker::rollbackNewSecret(std::uint32_t serial) {
    const auto run = [&]() -> Status {
        // The master key is read before the write lock is taken (a keychain prompt must not hold
        // the database).
        auto before = util::readKeyRow(db(), serial);
        if (!before) {
            return std::unexpected(std::move(before).error());
        }
        if (before->previousSecretKey) {
            if (auto master = masterKey(); !master) {
                return std::unexpected(std::move(master).error());
            }
        }
        auto tx = sql::Transaction::begin(db());
        if (!tx) {
            return std::unexpected(std::move(tx).error());
        }
        auto row = util::readKeyRow(db(), serial);
        if (!row) {
            return std::unexpected(std::move(row).error());
        }
        if (!row->exists) {
            return std::unexpected(unknownDevice(serial));
        }
        if (!row->previousSecretKey) {
            return tx->commit(); // nothing staged
        }
        auto previous = loadKey(serial, colPrevious, row->previousSecretKey);
        if (!previous) {
            return std::unexpected(std::move(previous).error());
        }
        if (auto done = storeKey(serial, colSecret, &**previous); !done) {
            return done;
        }
        if (auto done = storeKey(serial, colPrevious, nullptr); !done) {
            return done;
        }
        return tx->commit();
    };
    Status done = run();
    if (!done) {
        return std::unexpected(keyWriteError(std::move(done).error()));
    }
    return {};
}

} // namespace hwio::stickerdb
