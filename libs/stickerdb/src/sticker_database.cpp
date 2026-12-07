#include "hwio/stickerdb/sticker_database.h"

#include "hwio/core/bounded_queue.h"
#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/keychain.h"
#include "hwio/stickerdb/types.h"
#include "worker.h"
#include "worker_util.h"

#include <QLoggingCategory>
#include <QtLogging>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace hwio::stickerdb {

namespace {

// A request: runs with the worker, or with nullptr when the database is closing (then it reports
// `cancelled` to its caller instead of leaving a broken promise).
using Job = std::function<void(Worker*)>;

constexpr std::chrono::milliseconds popWait{200};

} // namespace

struct StickerDatabase::Shared {
    std::filesystem::path directory;
    BoundedQueue<Job> jobs{queueCapacity, OverflowPolicy::Reject};
    std::jthread thread;
};

std::string_view keychainFailureName(KeychainFailure failure) noexcept {
    switch (failure) {
    case KeychainFailure::NotFound:
        return "not found";
    case KeychainFailure::NoBackend:
        return "no keychain";
    case KeychainFailure::AccessDenied:
        return "access denied";
    case KeychainFailure::Timeout:
        return "timeout";
    case KeychainFailure::Other:
        return "failed";
    }
    return "failed";
}

StickerDatabase::StickerDatabase(Private /*unused*/, std::shared_ptr<Shared> shared)
    : m_shared(std::move(shared)) {}

StickerDatabase::~StickerDatabase() {
    m_shared->thread.request_stop();
    m_shared->jobs.close();
    if (m_shared->thread.joinable()) {
        m_shared->thread.join();
    }
}

const std::filesystem::path& StickerDatabase::directory() const noexcept {
    return m_shared->directory;
}

std::filesystem::path StickerDatabase::databaseFile(const std::filesystem::path& directory) {
    return directory / "stickers.sqlite";
}

std::filesystem::path StickerDatabase::keyFile(const std::filesystem::path& directory) {
    return directory / "master.key";
}

Result<std::unique_ptr<StickerDatabase>> StickerDatabase::open(Options options) {
    if (options.directory.empty()) {
        return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "no directory"));
    }
    auto shared = std::make_shared<Shared>();
    shared->directory = options.directory;
    std::promise<Status> opened;
    std::future<Status> openedFuture = opened.get_future();
    Worker::Config config{.directory = std::move(options.directory),
                          .keychain = std::move(options.keychain),
                          .busyTimeout = options.busyTimeout,
                          .retention = options.retention,
                          .clock = std::move(options.clock)};
    // The thread owns the Worker (and with it the QSqlDatabase connection and the keychain): it is
    // created, used and destroyed there only (ADR-0463). No exception leaves the thread (ADR-0007).
    shared->thread = std::jthread([raw = shared.get(), config = std::move(config),
                                   opened =
                                       std::move(opened)](const std::stop_token& stop) mutable {
        std::optional<Worker> worker;
        bool reported = false;
        const auto report = [&](Status status) {
            if (!reported) {
                reported = true;
                opened.set_value(std::move(status));
            }
        };
        try {
            worker.emplace(std::move(config));
            Status status = worker->open();
            const bool ok = status.has_value();
            report(std::move(status));
            if (ok) {
                while (!stop.stop_requested()) {
                    std::optional<Job> job = raw->jobs.pop(stop, popWait);
                    if (job) {
                        (*job)(&*worker);
                    }
                }
            }
        } catch (const std::exception& error) {
            qCCritical(log::lcSticker) << "Saved STICKERs: database thread failed:" << error.what();
            report(std::unexpected(makeError(ErrorCode::InternalUnexpected, error.what())));
        } catch (...) {
            qCCritical(log::lcSticker) << "Saved STICKERs: database thread failed";
            report(std::unexpected(makeError(ErrorCode::InternalUnexpected, "stickerdb thread")));
        }
        // Requests still queued are answered with `cancelled`.
        raw->jobs.close();
        while (std::optional<Job> job = raw->jobs.pop({}, std::chrono::milliseconds(0))) {
            (*job)(nullptr);
        }
        worker.reset();
    });
    Status status = openedFuture.get();
    if (!status) {
        shared->thread.request_stop();
        shared->jobs.close();
        shared->thread.join();
        return std::unexpected(std::move(status).error());
    }
    return std::make_unique<StickerDatabase>(Private{}, std::move(shared));
}

template <class T>
std::future<Result<T>> StickerDatabase::post(std::function<Result<T>(Worker&)> work) {
    auto promise = std::make_shared<std::promise<Result<T>>>();
    std::future<Result<T>> future = promise->get_future();
    Job job = [promise, work = std::move(work)](Worker* worker) {
        if (worker == nullptr) {
            promise->set_value(
                std::unexpected(makeError(ErrorCode::Cancelled, "the database is closing")));
            return;
        }
        try {
            promise->set_value(work(*worker));
        } catch (const std::exception& error) {
            promise->set_value(std::unexpected(makeError(
                ErrorCode::InternalUnexpected, std::string("stickerdb: ") + error.what())));
        } catch (...) {
            promise->set_value(
                std::unexpected(makeError(ErrorCode::InternalUnexpected, "stickerdb")));
        }
    };
    if (Status pushed = m_shared->jobs.push(std::move(job)); !pushed) {
        promise->set_value(std::unexpected(std::move(pushed).error()));
    }
    return future;
}

std::future<Result<DatabaseInfo>> StickerDatabase::info() {
    return post<DatabaseInfo>([](Worker& w) { return w.info(); });
}

std::future<Status> StickerDatabase::checkWritable() {
    return post<void>([](Worker& w) { return w.checkWritable(); });
}

std::future<Result<std::vector<StickerSummary>>> StickerDatabase::list(ListQuery query) {
    return post<std::vector<StickerSummary>>(
        [query = std::move(query)](Worker& w) { return w.list(query); });
}

std::future<Result<std::optional<StickerSummary>>> StickerDatabase::find(std::uint32_t serial) {
    return post<std::optional<StickerSummary>>([serial](Worker& w) { return w.find(serial); });
}

std::future<Status> StickerDatabase::add(NewSticker sticker) {
    return post<void>([sticker = std::move(sticker)](Worker& w) { return w.add(sticker); });
}

std::future<Status> StickerDatabase::rename(std::uint32_t serial, std::string name) {
    return post<void>(
        [serial, name = std::move(name)](Worker& w) { return w.rename(serial, name); });
}

std::future<Status> StickerDatabase::setTags(std::uint32_t serial, std::vector<std::string> tags) {
    return post<void>(
        [serial, tags = std::move(tags)](Worker& w) { return w.setTags(serial, tags); });
}

std::future<Result<std::size_t>> StickerDatabase::remove(std::vector<std::uint32_t> serials) {
    return post<std::size_t>(
        [serials = std::move(serials)](Worker& w) { return w.remove(serials); });
}

std::future<Result<std::vector<LogEntry>>> StickerDatabase::changeLog(std::uint32_t serial) {
    return post<std::vector<LogEntry>>([serial](Worker& w) { return w.changeLog(serial); });
}

std::future<Status> StickerDatabase::setRetention(Retention retention) {
    return post<void>([retention](Worker& w) { return w.setRetention(retention); });
}

std::future<Status>
StickerDatabase::recordRead(std::uint32_t serial, sticker::proto::BasicInfo info,
                            std::optional<sticker::proto::ConfigValues> config) {
    return post<void>([serial, info, config = std::move(config)](Worker& w) {
        return w.recordRead(serial, info, config);
    });
}

std::future<Status>
StickerDatabase::recordResult(std::uint32_t serial, std::string resultId,
                              std::optional<sticker::proto::ConfigValues> written) {
    return post<void>([serial, resultId = std::move(resultId), written = std::move(written)](
                          Worker& w) { return w.recordResult(serial, resultId, written); });
}

std::future<Result<std::optional<sticker::DeviceKeys>>>
StickerDatabase::findKeys(std::uint32_t serial) {
    return post<std::optional<sticker::DeviceKeys>>(
        [serial](Worker& w) { return w.findKeys(serial); });
}

std::future<Status> StickerDatabase::setKeys(std::uint32_t serial,
                                             std::optional<crypto::SecretKey> secretKey,
                                             std::optional<crypto::SecretKey> vendorKey) {
    // SecretKey is move-only; std::function needs a copyable callable.
    auto keys = std::make_shared<
        std::pair<std::optional<crypto::SecretKey>, std::optional<crypto::SecretKey>>>(
        std::move(secretKey), std::move(vendorKey));
    return post<void>(
        [serial, keys](Worker& w) { return w.setKeys(serial, keys->first, keys->second); });
}

std::future<Status> StickerDatabase::stageNewSecret(std::uint32_t serial, crypto::SecretKey next) {
    auto key = std::make_shared<crypto::SecretKey>(std::move(next));
    return post<void>([serial, key](Worker& w) { return w.stageNewSecret(serial, *key); });
}

std::future<Status> StickerDatabase::commitNewSecret(std::uint32_t serial) {
    return post<void>([serial](Worker& w) { return w.commitNewSecret(serial); });
}

std::future<Status> StickerDatabase::rollbackNewSecret(std::uint32_t serial) {
    return post<void>([serial](Worker& w) { return w.rollbackNewSecret(serial); });
}

std::future<Status> StickerDatabase::unlockKeys() {
    return post<void>([](Worker& w) { return w.unlockKeys(); });
}

std::future<Status> StickerDatabase::protectWithKeychain() {
    return post<void>([](Worker& w) { return w.protectWithKeychain(); });
}

std::future<Result<std::shared_ptr<const ImportPlan>>>
StickerDatabase::planImport(std::string text) {
    auto shared = std::make_shared<std::string>(std::move(text));
    return post<std::shared_ptr<const ImportPlan>>([shared](Worker& w) {
        auto plan = w.planImport(*shared);
        util::wipe(*shared);
        return plan;
    });
}

std::future<Result<ImportResult>>
StickerDatabase::applyImport(std::shared_ptr<const ImportPlan> plan, KeyConflictChoice choice) {
    return post<ImportResult>([plan = std::move(plan), choice](Worker& w) -> Result<ImportResult> {
        if (!plan) {
            return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "no import plan"));
        }
        return w.applyImport(*plan, choice);
    });
}

std::future<Result<ExportResult>> StickerDatabase::exportCsv(std::filesystem::path path,
                                                             ExportOptions options) {
    return post<ExportResult>([path = std::move(path), options = std::move(options)](Worker& w) {
        return w.exportCsv(path, options);
    });
}

} // namespace hwio::stickerdb
