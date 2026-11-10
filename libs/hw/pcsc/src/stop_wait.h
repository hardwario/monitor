#pragma once

// Small waiting helpers of the reader threads (private to libs/hw/pcsc).

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <thread>

namespace hwio::hw::pcsc::detail {

// Sleeps for `duration` or until stop is requested. Returns false when stopped.
inline bool sleepFor(const std::stop_token& stop, std::chrono::milliseconds duration) {
    std::mutex mutex;
    std::condition_variable_any cv;
    std::unique_lock lock(mutex);
    return !cv.wait_for(lock, stop, duration, [] { return false; }) && !stop.stop_requested();
}

// Waits up to `timeout` for `finished` to become true (polled every 10 ms).
inline bool waitFinished(const std::atomic<bool>& finished, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!finished.load(std::memory_order_acquire)) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}

} // namespace hwio::hw::pcsc::detail
