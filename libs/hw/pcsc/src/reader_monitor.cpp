#include "hwio/hw/pcsc/reader_monitor.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_quirks.h"
#include "hwio/hw/pcsc/types.h"
#include "stop_wait.h"

#include <QLoggingCategory>
#include <QString>
#include <QtLogging>

#include <algorithm>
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
#include <vector>

namespace hwio::hw::pcsc {

namespace {

constexpr std::chrono::milliseconds retryDelay{1000};

ReaderInfo infoOf(const ReaderState& state) {
    ReaderInfo info;
    info.name = state.reader;
    info.tagPresent =
        (state.eventState & state::present) != 0 && (state.eventState & state::mute) == 0;
    info.exclusive = (state.eventState & state::exclusive) != 0;
    if (info.tagPresent) {
        info.atr = state.atr;
    }
    info.quirks = quirksFor(state.reader).id;
    return info;
}

std::vector<ReaderState> statesOf(const std::vector<std::string>& names,
                                  const std::vector<ReaderState>& previous) {
    std::vector<ReaderState> states;
    states.reserve(names.size());
    for (const std::string& name : names) {
        ReaderState state;
        state.reader = name;
        const auto it = std::ranges::find(previous, name, &ReaderState::reader);
        state.currentState =
            it != previous.end() ? (it->eventState & ~state::changed) : state::unaware;
        states.push_back(std::move(state));
    }
    return states;
}

std::vector<ReaderInfo> snapshotOf(const std::vector<ReaderState>& states) {
    std::vector<ReaderInfo> readers;
    readers.reserve(states.size());
    for (const ReaderState& state : states) {
        readers.push_back(infoOf(state));
    }
    std::ranges::sort(readers, {}, &ReaderInfo::name);
    return readers;
}

} // namespace

Result<std::vector<ReaderInfo>> enumerateReaders(IPcscApi& api) {
    auto context = api.establish();
    if (!context) {
        return std::unexpected(std::move(context).error());
    }
    auto names = api.listReaders(*context);
    if (!names) {
        return std::unexpected(std::move(names).error());
    }
    std::vector<ReaderState> states = statesOf(*names, {});
    if (!states.empty()) {
        auto changed = api.waitStatusChange(*context, states, std::chrono::milliseconds(0));
        if (!changed) {
            return std::unexpected(std::move(changed).error());
        }
    }
    return snapshotOf(states);
}

ReaderMonitor::ReaderMonitor(std::shared_ptr<IPcscApi> api, Wake wake)
    : m_api(std::move(api)), m_wake(std::move(wake)) {}

ReaderMonitor::~ReaderMonitor() { stop(); }

void ReaderMonitor::start() {
    if (m_thread.joinable()) {
        return;
    }
    m_finished.store(false);
    m_thread = std::jthread([this](const std::stop_token& stop) {
        run(stop);
        m_finished.store(true, std::memory_order_release);
    });
}

void ReaderMonitor::stop() {
    if (!m_thread.joinable()) {
        return;
    }
    m_thread.request_stop();
    {
        const std::scoped_lock lock(m_contextMutex);
        if (m_hasContext) {
            m_api->cancel(m_context); // the only cross-thread PC/SC call (ADR-0341)
        }
    }
    if (!detail::waitFinished(m_finished, stopWarningAfter)) {
        qCWarning(log::lcNfc) << "The NFC reader monitor did not stop within"
                              << stopWarningAfter.count() << "ms; still waiting";
    }
    m_thread.join();
}

std::optional<MonitorEvent> ReaderMonitor::pop() {
    return m_events.pop({}, std::chrono::milliseconds(0));
}

std::optional<MonitorEvent> ReaderMonitor::wait(std::chrono::milliseconds timeout) {
    return m_events.pop({}, timeout);
}

std::uint64_t ReaderMonitor::droppedCount() const { return m_events.droppedCount(); }

void ReaderMonitor::publish(MonitorEvent event) {
    if (m_events.push(std::move(event))) {
        if (m_wake) {
            m_wake();
        }
    }
}

void ReaderMonitor::publishError(const Error& error, bool forgetReaders) {
    if (m_lastError != error.detail) {
        m_lastError = error.detail;
        if (forgetReaders) {
            m_last.reset();
        }
        publish(MonitorEvent{.readers = {}, .error = error});
    }
}

ReaderMonitor::Step ReaderMonitor::pollOnce(const std::stop_token& stop, Context& context) {
    auto names = m_api->listReaders(context);
    if (!names) {
        if (names.error().code == ErrorCode::DependencyPcscNotFound) {
            return Step::Reestablish; // service gone
        }
        publishError(names.error(), false);
        detail::sleepFor(stop, retryDelay);
        return Step::Continue;
    }
    std::vector<ReaderState> states = statesOf(*names, m_previous);
    if (m_usePnp) {
        ReaderState pnp;
        pnp.reader = std::string(pnpNotificationReader);
        pnp.currentState = static_cast<std::uint32_t>(names->size()) << 16U;
        states.push_back(std::move(pnp));
    }
    auto changed = m_api->waitStatusChange(context, states, pollTimeout);
    if (!changed) {
        const ErrorCode code = changed.error().code;
        if (code == ErrorCode::Cancelled) {
            return Step::Reestablish;
        }
        if (code == ErrorCode::DependencyPcscNotFound) {
            m_lastError.reset();
            publishError(changed.error(), true);
            return Step::Reestablish;
        }
        if (code == ErrorCode::NfcNoReader && m_usePnp) {
            // A reader went away during the wait, or the PnP reader is not supported (older
            // macOS): list again; drop PnP after a failure without readers.
            m_usePnp = !names->empty();
        } else {
            qCDebug(log::lcNfc).noquote()
                << "SCardGetStatusChange:" << QString::fromStdString(changed.error().detail);
            detail::sleepFor(stop, std::chrono::milliseconds(100));
        }
        m_previous.clear();
        return Step::Continue;
    }
    if (m_usePnp) {
        states.pop_back();
    }
    // A change report, or the first round (without one) for a new reader list.
    if (*changed == StatusChange::Changed || names->size() != m_previous.size()) {
        m_previous = states;
    }
    std::vector<ReaderInfo> snapshot = snapshotOf(m_previous);
    if (!m_last || *m_last != snapshot || m_lastError) {
        m_last = snapshot;
        m_lastError.reset();
        publish(MonitorEvent{.readers = std::move(snapshot), .error = std::nullopt});
    }
    return Step::Continue;
}

void ReaderMonitor::run(const std::stop_token& stop) {
    while (!stop.stop_requested()) {
        auto context = m_api->establish();
        if (!context) {
            publishError(context.error(), true);
            detail::sleepFor(stop, retryDelay);
            continue;
        }
        {
            const std::scoped_lock lock(m_contextMutex);
            m_context = context->raw();
            m_hasContext = true;
        }
        // stop() may have cancelled before the handle was published: checked by the loop.
        while (!stop.stop_requested() && pollOnce(stop, *context) == Step::Continue) {
        }
        const std::scoped_lock lock(m_contextMutex);
        m_hasContext = false;
        // The context is released at the end of this iteration (on the monitor thread).
    }
}

} // namespace hwio::hw::pcsc
