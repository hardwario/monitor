#pragma once

// ReaderMonitor - watches the PC/SC readers and their tags on its own owned std::jthread
// (plan 0041, ADR-0341). It waits on SCardGetStatusChange (with the PnP notification reader and a
// 1 s timeout, after which the reader list is read again) and publishes a full snapshot of the
// readers whenever it changes.
//
// Bound: at most eventCapacity pending events; when full the oldest is dropped and counted
// (droppedCount). The wake function is called on the monitor thread after each new event; it must
// be cheap and thread-safe (e.g. a queued invokeMethod).
//
// Thread safety: start()/stop() from the owner thread; pop()/wait()/droppedCount() from any thread.

#include "hwio/core/bounded_queue.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace hwio::hw::pcsc {

struct MonitorEvent {
    std::vector<ReaderInfo> readers; // the current readers (sorted by name)
    // Set while PC/SC is not usable (no service, ...); `readers` is then empty.
    std::optional<Error> error;
};

// One-shot list of the readers and their tag state, without a thread (`hwio nfc readers`).
// The SAM slots of combined readers are listed like any other reader. Errors: those of
// IPcscApi::establish / listReaders / waitStatusChange.
[[nodiscard]] Result<std::vector<ReaderInfo>> enumerateReaders(IPcscApi& api);

class ReaderMonitor {
public:
    static constexpr std::size_t eventCapacity = 64;
    static constexpr std::chrono::milliseconds pollTimeout{1000};
    static constexpr std::chrono::milliseconds stopWarningAfter{3000};

    using Wake = std::function<void()>;

    explicit ReaderMonitor(std::shared_ptr<IPcscApi> api, Wake wake = {});
    ~ReaderMonitor();
    ReaderMonitor(const ReaderMonitor&) = delete;
    ReaderMonitor& operator=(const ReaderMonitor&) = delete;
    ReaderMonitor(ReaderMonitor&&) = delete;
    ReaderMonitor& operator=(ReaderMonitor&&) = delete;

    void start();
    // Idempotent: cancels the wait (SCardCancel), joins the thread (a warning after
    // stopWarningAfter, then it keeps waiting, ADR-0130).
    void stop();

    [[nodiscard]] std::optional<MonitorEvent> pop();
    [[nodiscard]] std::optional<MonitorEvent> wait(std::chrono::milliseconds timeout);
    [[nodiscard]] std::uint64_t droppedCount() const;

private:
    enum class Step : std::uint8_t { Continue, Reestablish };

    void run(const std::stop_token& stop);
    [[nodiscard]] Step pollOnce(const std::stop_token& stop, Context& context);
    void publish(MonitorEvent event);
    void publishError(const Error& error, bool forgetReaders);

    std::shared_ptr<IPcscApi> m_api;
    Wake m_wake;
    BoundedQueue<MonitorEvent> m_events{eventCapacity, OverflowPolicy::DropOldest};
    std::mutex m_contextMutex;
    RawHandle m_context = 0;   // guarded by m_contextMutex; the monitor thread's context
    bool m_hasContext = false; // guarded by m_contextMutex
    std::atomic<bool> m_finished{false};
    // Monitor-thread state.
    std::optional<std::vector<ReaderInfo>> m_last;
    std::optional<std::string> m_lastError;
    std::vector<ReaderState> m_previous;
    bool m_usePnp = true;
    std::jthread m_thread;
};

} // namespace hwio::hw::pcsc
