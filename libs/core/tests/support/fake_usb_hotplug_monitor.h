#pragma once

// A fake IUsbHotplugMonitor for tests of libs/core and the GUI (plan 0078 step 8b, ADR-0514):
// fire() reports arrivals as an OS callback would, from any thread, through the real coalescing
// core (IUsbHotplugMonitor::reportArrival). start() can be made to fail (the Linux socket that
// cannot be opened). Target hwio::core_test_support.
// Thread-safe: m_mutex guards m_listening, so stopListening() is the same barrier as for the real
// implementations (no fire() reports after it returns); the counters are atomic.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_hotplug_monitor.h"

#include <atomic>
#include <expected>
#include <mutex>
#include <optional>
#include <utility>

namespace hwio::test {

class FakeUsbHotplugMonitor final : public diag::IUsbHotplugMonitor {
public:
    FakeUsbHotplugMonitor() = default;
    FakeUsbHotplugMonitor(const FakeUsbHotplugMonitor&) = delete;
    FakeUsbHotplugMonitor& operator=(const FakeUsbHotplugMonitor&) = delete;
    FakeUsbHotplugMonitor(FakeUsbHotplugMonitor&&) = delete;
    FakeUsbHotplugMonitor& operator=(FakeUsbHotplugMonitor&&) = delete;
    ~FakeUsbHotplugMonitor() override { stop(); }

    // The next start() fails with `error` (nullopt: succeeds).
    void failStart(std::optional<Error> error) {
        const std::scoped_lock lock(m_mutex);
        m_startError = std::move(error);
    }

    // `count` SEGGER arrivals; ignored while not listening. Any thread.
    void fire(int count = 1) {
        const std::scoped_lock lock(m_mutex);
        if (!m_listening) {
            return;
        }
        for (int i = 0; i < count; ++i) {
            reportArrival();
        }
    }

    [[nodiscard]] int startCount() const { return m_startCount.load(); }
    [[nodiscard]] int stopCount() const { return m_stopCount.load(); }

protected:
    [[nodiscard]] Status startListening() override {
        ++m_startCount;
        const std::scoped_lock lock(m_mutex);
        if (m_startError) {
            return std::unexpected(*m_startError);
        }
        m_listening = true;
        return {};
    }

    void stopListening() noexcept override {
        ++m_stopCount;
        const std::scoped_lock lock(m_mutex);
        m_listening = false;
    }

private:
    std::mutex m_mutex;
    bool m_listening = false;          // m_mutex
    std::optional<Error> m_startError; // m_mutex
    std::atomic<int> m_startCount{0};
    std::atomic<int> m_stopCount{0};
};

} // namespace hwio::test
