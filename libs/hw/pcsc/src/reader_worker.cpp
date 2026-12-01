#include "hwio/hw/pcsc/reader_worker.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/iso15693_link.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "stop_wait.h"

#include <QLoggingCategory>
#include <QString>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace hwio::hw::pcsc {

Result<ITagLink*> ReaderWorker::Session::acquire(std::chrono::milliseconds wait) {
    return m_worker.acquireLink(m_stop, wait);
}

void ReaderWorker::Session::release(Disposition disposition) noexcept {
    m_worker.releaseLink(disposition);
}

ReaderWorker::ReaderWorker(std::shared_ptr<IPcscApi> api, std::string reader)
    : ReaderWorker(std::move(api), std::move(reader), Options{}) {}

ReaderWorker::ReaderWorker(std::shared_ptr<IPcscApi> api, std::string reader, Options options)
    : m_api(std::move(api)), m_reader(std::move(reader)), m_options(std::move(options)) {
    m_thread = std::jthread([this](const std::stop_token& stop) {
        run(stop);
        m_finished.store(true, std::memory_order_release);
    });
}

ReaderWorker::~ReaderWorker() { stop(); }

Status ReaderWorker::post(Job job) { return m_jobs.push(std::move(job)); }

void ReaderWorker::requestStop() {
    {
        const std::scoped_lock lock(m_stopMutex);
        if (m_stopRequested) {
            return;
        }
        m_stopRequested = true;
    }
    m_thread.request_stop();
    m_jobs.close();
    const std::scoped_lock lock(m_cancelMutex);
    if (m_cancelHandle) {
        m_api->cancel(*m_cancelHandle); // the only cross-thread PC/SC call (ADR-0341)
    }
}

void ReaderWorker::stop() {
    requestStop();
    {
        const std::scoped_lock lock(m_stopMutex);
        if (m_joined) {
            return;
        }
        m_joined = true;
    }
    if (!detail::waitFinished(m_finished, stopWarningAfter)) {
        qCWarning(log::lcNfc).noquote()
            << "The NFC reader thread of" << QString::fromStdString(m_reader)
            << "did not stop within" << stopWarningAfter.count() << "ms; still waiting";
    }
    m_thread.join();
}

void ReaderWorker::run(const std::stop_token& stop) {
    Session session(*this, stop, m_reader);
    while (!stop.stop_requested()) {
        std::optional<Job> job = m_jobs.pop(stop, std::chrono::milliseconds(500));
        if (!job) {
            if (m_jobs.isClosed()) {
                break;
            }
            continue;
        }
        (*job)(session);
    }
    if (m_options.onExit) {
        m_options.onExit(session);
    }
    releaseLink(Disposition::Leave);
    {
        const std::scoped_lock lock(m_cancelMutex);
        m_cancelHandle.reset();
    }
    m_context.reset();
}

Status ReaderWorker::ensureContext() {
    if (m_context.valid()) {
        return {};
    }
    auto context = m_api->establish();
    if (!context) {
        return std::unexpected(std::move(context).error());
    }
    m_context = std::move(*context);
    const std::scoped_lock lock(m_cancelMutex);
    m_cancelHandle = m_context.raw();
    return {};
}

Result<ITagLink*> ReaderWorker::acquireLink(const std::stop_token& stop,
                                            std::chrono::milliseconds wait) {
    if (m_link && m_link->isOpen()) {
        return m_link.get();
    }
    const auto deadline = std::chrono::steady_clock::now() + wait;
    Error lastError = makeError(ErrorCode::NfcNoTag, "no tag on " + m_reader);
    // The reader state last seen (with its event counter): the next wait blocks until it changes.
    std::uint32_t known = state::unaware;
    while (true) {
        if (stop.stop_requested()) {
            return std::unexpected(makeError(ErrorCode::Cancelled, "the reader was closed"));
        }
        if (auto context = ensureContext(); !context) {
            return std::unexpected(std::move(context).error());
        }
        if (!m_link) {
            m_link = std::make_unique<Iso15693Link>(*m_api, m_context, m_reader, m_options.sleeper,
                                                    stop);
        }
        auto opened = m_link->open();
        if (opened) {
            if (auto uid = m_link->tagId(); uid) {
                qCDebug(log::lcNfc).noquote() << "tag" << QString::fromStdString(tagIdText(*uid))
                                              << "on" << QString::fromStdString(m_reader);
            }
            return m_link.get();
        }
        const ErrorCode code = opened.error().code;
        if (code != ErrorCode::NfcNoTag && code != ErrorCode::NfcTagLost) {
            if (code == ErrorCode::DependencyPcscNotFound) {
                m_link.reset();
                const std::scoped_lock lock(m_cancelMutex);
                m_cancelHandle.reset();
                m_context.reset();
            }
            return std::unexpected(std::move(opened).error());
        }
        lastError = std::move(opened).error();
        if (auto waited = waitForCard(stop, deadline, known); !waited) {
            if (waited.error().code == ErrorCode::Timeout) {
                return std::unexpected(makeError(ErrorCode::NfcNoTag, lastError.detail));
            }
            return std::unexpected(std::move(waited).error());
        }
    }
}

Status ReaderWorker::waitForCard(const std::stop_token& stop,
                                 std::chrono::steady_clock::time_point deadline,
                                 std::uint32_t& known) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
        return std::unexpected(makeError(ErrorCode::Timeout, "no tag"));
    }
    // Wait for a card event on this reader (cancelled by stop()).
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
    std::array<ReaderState, 1> states{};
    states[0].reader = m_reader;
    states[0].currentState = known;
    auto changed =
        m_api->waitStatusChange(m_context, states, std::min(remaining, m_options.statusPoll));
    if (!changed) {
        if (changed.error().code == ErrorCode::Cancelled) {
            return std::unexpected(makeError(ErrorCode::Cancelled, "the reader was closed"));
        }
        // A reader that vanished or another failure: back off briefly and try again.
        detail::sleepFor(stop, std::chrono::milliseconds(50));
        return {};
    }
    if (*changed == StatusChange::Changed) {
        known = states[0].eventState & ~state::changed;
    }
    return {};
}

void ReaderWorker::releaseLink(Disposition disposition) noexcept {
    if (m_link) {
        m_link->close(disposition);
        m_link.reset();
    }
}

} // namespace hwio::hw::pcsc
