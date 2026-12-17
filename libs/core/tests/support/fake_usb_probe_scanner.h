#pragma once

// A fake IUsbProbeScanner for tests of libs/core, libs/diag and libs/device (plan 0047 A1):
// returns a configurable result and counts scan() calls. Target hwio::core_test_support.
// Thread-safe (a registry's scanner is called from the session worker threads): m_mutex guards
// the result, the count is atomic.

#include "hwio/core/result.h"
#include "hwio/core/usb_probe_scanner.h"

#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

namespace hwio::test {

class FakeUsbProbeScanner final : public diag::IUsbProbeScanner {
public:
    FakeUsbProbeScanner() = default;
    explicit FakeUsbProbeScanner(Result<std::vector<diag::UsbProbeDevice>> result)
        : m_result(std::move(result)) {}

    void setResult(Result<std::vector<diag::UsbProbeDevice>> result) {
        const std::scoped_lock lock(m_mutex);
        m_result = std::move(result);
    }
    [[nodiscard]] int scanCount() const { return m_scanCount.load(); }

    [[nodiscard]] Result<std::vector<diag::UsbProbeDevice>> scan() override {
        ++m_scanCount;
        const std::scoped_lock lock(m_mutex);
        return m_result;
    }

private:
    Result<std::vector<diag::UsbProbeDevice>> m_result = std::vector<diag::UsbProbeDevice>{};
    std::atomic<int> m_scanCount{0};
    std::mutex m_mutex;
};

} // namespace hwio::test
