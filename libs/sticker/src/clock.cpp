#include "hwio/sticker/clock.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>

namespace hwio::sticker {

bool SystemClock::sleepFor(std::chrono::milliseconds duration) {
    std::mutex mutex;
    std::condition_variable_any cv;
    std::unique_lock lock(mutex);
    return !cv.wait_for(lock, m_stop, duration, [] { return false; }) && !m_stop.stop_requested();
}

} // namespace hwio::sticker
