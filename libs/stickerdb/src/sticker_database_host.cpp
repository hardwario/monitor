#include "hwio/stickerdb/sticker_database_host.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/database_key_provider.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"

#include <QFile>
#include <QIODevice>
#include <QLoggingCategory>
#include <QString>
#include <QtTypes>

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <future>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>

namespace hwio::stickerdb {

namespace {

constexpr std::chrono::milliseconds popWait{200};

#ifdef HWIO_STICKERDB_TEST_KEYS
Result<sticker::KeyStore> loadTestKeys(const std::filesystem::path& file) {
    return sticker::KeyStore::load(file);
}
#endif

// The file's text, at most maxImportFileSize bytes.
Result<std::string> readImportFile(const std::filesystem::path& file) {
    QFile in(QString::fromStdU16String(file.u16string()));
    if (!in.open(QIODevice::ReadOnly)) {
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed,
                      std::format("{}: {}", file.string(), in.errorString().toStdString())));
    }
    if (in.size() > static_cast<qint64>(maxImportFileSize)) {
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed,
                      std::format("{}: larger than {} bytes", file.string(), maxImportFileSize)));
    }
    const QByteArray bytes = in.read(static_cast<qint64>(maxImportFileSize) + 1);
    return bytes.toStdString();
}

} // namespace

Result<StickerDatabase*> StickerDatabaseHost::Access::database() {
    if (!m_opened) {
        if (!m_open) {
            m_opened.emplace(std::unexpected(makeError(
                ErrorCode::StickerDbUnavailable, "no database of saved STICKERs in this run")));
        } else {
            m_opened.emplace(m_open());
            if (!*m_opened) {
                qCWarning(log::lcSticker)
                    << "Saved STICKERs: the database could not be opened:"
                    << QString::fromStdString(std::string(idOf(m_opened->error().code)))
                    << QString::fromStdString(m_opened->error().detail);
            }
        }
    }
    if (!*m_opened) {
        return std::unexpected(m_opened->error());
    }
    return m_opened->value().get();
}

StickerDatabaseHost::StickerDatabaseHost(Options options)
    : m_directory(options.open ? std::move(options.directory) : std::filesystem::path()) {
#ifdef HWIO_STICKERDB_TEST_KEYS
    m_thread = std::jthread(
        [this, open = std::move(options.open),
         testKeyFile = std::move(options.testKeyFile)](const std::stop_token& stop) mutable {
            // Access (and with it the database) lives and dies on this thread.
            Access access(std::move(open));
            access.m_testKeyFile = std::move(testKeyFile);
            runJobs(stop, access);
        });
#else
    m_thread =
        std::jthread([this, open = std::move(options.open)](const std::stop_token& stop) mutable {
            // Access (and with it the database) lives and dies on this thread.
            Access access(std::move(open));
            runJobs(stop, access);
        });
#endif
}

StickerDatabaseHost::~StickerDatabaseHost() {
    m_thread.request_stop();
    m_queue.close();
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void StickerDatabaseHost::runJobs(const std::stop_token& stop, Access& access) {
    while (!stop.stop_requested()) {
        std::optional<Job> job = m_queue.pop(stop, popWait);
        if (job) {
            (*job)(&access);
        }
    }
    // Requests still queued are answered with `cancelled`.
    m_queue.close();
    while (std::optional<Job> job = m_queue.pop({}, std::chrono::milliseconds(0))) {
        (*job)(nullptr);
    }
}

Status StickerDatabaseHost::push(Job job) { return m_queue.push(std::move(job)); }

Error StickerDatabaseHost::closedError() {
    return makeError(ErrorCode::Cancelled, "the database of saved STICKERs is closing");
}

Error StickerDatabaseHost::unexpectedError() {
    return makeError(ErrorCode::InternalUnexpected, "stickerdb host");
}

#ifdef HWIO_STICKERDB_TEST_KEYS
std::future<Status> StickerDatabaseHost::setTestKeyFile(std::filesystem::path file) {
    return post<void>([file = std::move(file)](Access& access) -> Status {
        access.m_testKeyFile = file;
        return {};
    });
}
#endif

std::future<Result<std::optional<sticker::DeviceKeys>>>
StickerDatabaseHost::findKeys(std::uint32_t serial) {
    return post<std::optional<sticker::DeviceKeys>>(
        [serial](Access& access) -> Result<std::optional<sticker::DeviceKeys>> {
#ifdef HWIO_STICKERDB_TEST_KEYS
            if (!access.testKeyFile().empty()) {
                auto keys = loadTestKeys(access.testKeyFile());
                if (!keys) {
                    return std::unexpected(std::move(keys).error());
                }
                return std::as_const(*keys).find(serial);
            }
#endif
            Result<StickerDatabase*> database = access.database();
            if (!database) {
                return std::unexpected(std::move(database).error());
            }
            return DatabaseKeyProvider(**database).lookup(serial);
        });
}

namespace {

// A key change on the provider of this run (the test key file or the database).
template <class Change>
Status changeKeys(StickerDatabaseHost::Access& access, const Change& change) {
#ifdef HWIO_STICKERDB_TEST_KEYS
    if (!access.testKeyFile().empty()) {
        auto keys = loadTestKeys(access.testKeyFile());
        if (!keys) {
            return std::unexpected(std::move(keys).error());
        }
        return change(static_cast<sticker::IKeyProvider&>(*keys));
    }
#endif
    Result<StickerDatabase*> database = access.database();
    if (!database) {
        return std::unexpected(std::move(database).error());
    }
    DatabaseKeyProvider provider(**database);
    return change(static_cast<sticker::IKeyProvider&>(provider));
}

} // namespace

std::future<Status> StickerDatabaseHost::stageNewSecret(std::uint32_t serial,
                                                        crypto::SecretKey next) {
    auto shared = std::make_shared<const crypto::SecretKey>(std::move(next));
    return post<void>([serial, shared](Access& access) -> Status {
        return changeKeys(access, [&](sticker::IKeyProvider& keys) {
            return keys.stageNewSecret(serial, *shared);
        });
    });
}

std::future<Status> StickerDatabaseHost::commitNewSecret(std::uint32_t serial) {
    return post<void>([serial](Access& access) -> Status {
        return changeKeys(
            access, [&](sticker::IKeyProvider& keys) { return keys.commitNewSecret(serial); });
    });
}

std::future<Status> StickerDatabaseHost::rollbackNewSecret(std::uint32_t serial) {
    return post<void>([serial](Access& access) -> Status {
        return changeKeys(
            access, [&](sticker::IKeyProvider& keys) { return keys.rollbackNewSecret(serial); });
    });
}

std::future<Status>
StickerDatabaseHost::recordRead(std::uint32_t serial, sticker::proto::BasicInfo info,
                                std::optional<sticker::proto::ConfigValues> config) {
    return run<void>([serial, info, config = std::move(config)](StickerDatabase& db) mutable {
        return takeResult(db.recordRead(serial, info, std::move(config)));
    });
}

std::future<Status>
StickerDatabaseHost::recordResult(std::uint32_t serial, std::string resultId,
                                  std::optional<sticker::proto::ConfigValues> written) {
    return run<void>([serial, resultId = std::move(resultId),
                      written = std::move(written)](StickerDatabase& db) mutable {
        return takeResult(db.recordResult(serial, std::move(resultId), std::move(written)));
    });
}

std::future<Result<KeyFileImport>>
StickerDatabaseHost::importKeyFileOnce(std::filesystem::path file) {
    return run<KeyFileImport>([file =
                                   std::move(file)](StickerDatabase& db) -> Result<KeyFileImport> {
        Result<DatabaseInfo> info = takeResult(db.info());
        if (!info) {
            return std::unexpected(std::move(info).error());
        }
        if (info->stickers > 0) {
            return KeyFileImport{
                .outcome = KeyFileImport::Outcome::NotEmpty, .stickers = 0, .error = std::nullopt};
        }
        Result<std::string> text = readImportFile(file);
        if (!text) {
            return KeyFileImport{.outcome = KeyFileImport::Outcome::Unreadable,
                                 .stickers = 0,
                                 .error = std::move(text).error()};
        }
        Result<std::shared_ptr<const ImportPlan>> plan =
            takeResult(db.planImport(std::move(*text)));
        if (!plan) {
            if (plan.error().code == ErrorCode::StickerDbImportInvalid) {
                return KeyFileImport{.outcome = KeyFileImport::Outcome::Unreadable,
                                     .stickers = 0,
                                     .error = std::move(plan).error()};
            }
            return std::unexpected(std::move(plan).error());
        }
        Result<ImportResult> applied =
            takeResult(db.applyImport(std::move(*plan), KeyConflictChoice::UseFileKeys));
        if (!applied) {
            return std::unexpected(std::move(applied).error());
        }
        return KeyFileImport{.outcome = KeyFileImport::Outcome::Imported,
                             .stickers = applied->added + applied->updated,
                             .error = std::nullopt};
    });
}

std::future<Result<std::shared_ptr<const ImportPlan>>>
StickerDatabaseHost::planImportFile(std::filesystem::path file) {
    return run<std::shared_ptr<const ImportPlan>>(
        [file = std::move(file)](StickerDatabase& db) -> Result<std::shared_ptr<const ImportPlan>> {
            Result<std::string> text = readImportFile(file);
            if (!text) {
                return std::unexpected(std::move(text).error());
            }
            return takeResult(db.planImport(std::move(*text)));
        });
}

Result<std::optional<sticker::DeviceKeys>> HostKeyProvider::lookup(std::uint32_t serial) {
    Result<std::optional<sticker::DeviceKeys>> found = takeResult(m_host->findKeys(serial));
    if (found) {
        m_lastError.reset();
    } else {
        m_lastError = found.error();
    }
    return found;
}

std::optional<sticker::DeviceKeys> HostKeyProvider::find(std::uint32_t serial) {
    Result<std::optional<sticker::DeviceKeys>> found = lookup(serial);
    if (!found) {
        return std::nullopt;
    }
    return std::move(*found);
}

Status HostKeyProvider::stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next) {
    return takeResult(m_host->stageNewSecret(serial, next.clone()));
}

Status HostKeyProvider::commitNewSecret(std::uint32_t serial) {
    return takeResult(m_host->commitNewSecret(serial));
}

Status HostKeyProvider::rollbackNewSecret(std::uint32_t serial) {
    return takeResult(m_host->rollbackNewSecret(serial));
}

} // namespace hwio::stickerdb
