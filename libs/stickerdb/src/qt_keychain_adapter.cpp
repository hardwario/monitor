// QtKeychainAdapter - IKeychain over QtKeychain 0.18.0 (plan 0068, ADR-0464). The only code that
// calls QtKeychain (third-party API behind an adapter, CLAUDE.md).

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"
#include "hwio/stickerdb/keychain.h"
#include "hwio/stickerdb/system_keychain.h"

#include <QByteArray>
#include <QEventLoop>
#include <QLoggingCategory>
#include <QObject>
#include <QStandardPaths>
#include <QString>
#include <QTimer>
#include <QtLogging>
#include <QtTypes>
#include <qtkeychain/keychain.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace hwio::stickerdb {

namespace {

// The thread QtKeychain's process-wide job queue belongs to (the first thread that ran a job).
std::atomic<std::thread::id>& keychainThread() {
    static std::atomic<std::thread::id> thread{};
    return thread;
}

KeychainFailure failureOf(QKeychain::Error error) {
    switch (error) {
    case QKeychain::EntryNotFound:
        return KeychainFailure::NotFound;
    case QKeychain::NoBackendAvailable:
    case QKeychain::NotImplemented:
        return KeychainFailure::NoBackend;
    case QKeychain::AccessDeniedByUser:
    case QKeychain::AccessDenied:
        return KeychainFailure::AccessDenied;
    case QKeychain::NoError:
    case QKeychain::CouldNotDeleteEntry:
    case QKeychain::OtherError:
        return KeychainFailure::Other;
    }
    return KeychainFailure::Other;
}

class QtKeychainAdapter final : public IKeychain {
public:
    [[nodiscard]] std::expected<crypto::Aes256Key, KeychainError>
    read(std::string_view key) override {
        QKeychain::ReadPasswordJob job(service());
        if (auto done = run(job, key); !done) {
            return std::unexpected(std::move(done).error());
        }
        QByteArray data = job.binaryData();
        if (data.size() != static_cast<qsizetype>(crypto::Aes256Key::size)) {
            data.fill('\0');
            return std::unexpected(
                KeychainError{.failure = KeychainFailure::Other,
                              .detail = std::format("entry of {} B", data.size())});
        }
        std::array<std::byte, crypto::Aes256Key::size> bytes{};
        std::ranges::transform(data, bytes.begin(),
                               [](char c) { return static_cast<std::byte>(c); });
        data.fill('\0');
        crypto::Aes256Key value = crypto::Aes256Key::fromBytes(bytes);
        std::ranges::fill(bytes, std::byte{0});
        return value;
    }

    [[nodiscard]] std::expected<void, KeychainError>
    write(std::string_view key, const crypto::Aes256Key& value) override {
        QKeychain::WritePasswordJob job(service());
        QByteArray data;
        data.reserve(static_cast<qsizetype>(crypto::Aes256Key::size));
        for (const std::byte b : value.bytes()) {
            data.append(static_cast<char>(b));
        }
        job.setBinaryData(data);
        data.fill('\0');
        return run(job, key);
    }

    [[nodiscard]] std::expected<void, KeychainError> remove(std::string_view key) override {
        QKeychain::DeletePasswordJob job(service());
        auto done = run(job, key);
        if (!done && done.error().failure == KeychainFailure::NotFound) {
            return {};
        }
        return done;
    }

private:
    static QString service() {
        return QString::fromLatin1(keychainService.data(),
                                   static_cast<qsizetype>(keychainService.size()));
    }

    // Runs `job` on this thread with a local event loop, at most keychainTimeout.
    static std::expected<void, KeychainError> run(QKeychain::Job& job, std::string_view key) {
        std::thread::id expected{};
        const std::thread::id self = std::this_thread::get_id();
        if (!keychainThread().compare_exchange_strong(expected, self) && expected != self) {
            return std::unexpected(
                KeychainError{.failure = KeychainFailure::Other,
                              .detail = "QtKeychain is in use by another thread of this process"});
        }
        job.setAutoDelete(false);
        job.setInsecureFallback(false);
        job.setKey(QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size())));
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        bool finished = false;
        QObject::connect(&job, &QKeychain::Job::finished, &loop, [&finished, &loop] {
            finished = true;
            loop.quit();
        });
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(std::chrono::duration_cast<std::chrono::milliseconds>(keychainTimeout));
        job.start();
        loop.exec();
        if (!finished) {
            qCWarning(log::lcSticker) << "Saved STICKERs: no answer from the system keychain";
            return std::unexpected(
                KeychainError{.failure = KeychainFailure::Timeout, .detail = "no answer in 30 s"});
        }
        if (job.error() != QKeychain::NoError) {
            return std::unexpected(KeychainError{.failure = failureOf(job.error()),
                                                 .detail = job.errorString().toStdString()});
        }
        return {};
    }
};

} // namespace

Result<std::unique_ptr<IKeychain>> createSystemKeychain() {
    // D18: a test process never reaches the OS keychain.
    if (QStandardPaths::isTestModeEnabled()) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected,
                                         "the system keychain is not used in test mode"));
    }
    return std::make_unique<QtKeychainAdapter>();
}

} // namespace hwio::stickerdb
