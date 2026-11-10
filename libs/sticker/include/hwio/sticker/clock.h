#pragma once

// The time seam of the STICKER protocol code (plan 0041): every wait of the mailbox driver and the
// session goes through a Clock, so the tests run on virtual time (as the Manager's tests do).

#include <chrono>
#include <stop_token>
#include <utility>

namespace hwio::sticker {

class Clock {
public:
    Clock() = default;
    virtual ~Clock() = default;
    Clock(const Clock&) = delete;
    Clock& operator=(const Clock&) = delete;
    Clock(Clock&&) = delete;
    Clock& operator=(Clock&&) = delete;

    [[nodiscard]] virtual std::chrono::steady_clock::time_point now() = 0;
    // Sleeps for `duration`; false when the operation was stopped meanwhile.
    [[nodiscard]] virtual bool sleepFor(std::chrono::milliseconds duration) = 0;
    [[nodiscard]] virtual bool stopRequested() const = 0;
};

// Real time; sleeps end early when `stop` is requested.
class SystemClock final : public Clock {
public:
    explicit SystemClock(std::stop_token stop = {}) : m_stop(std::move(stop)) {}

    [[nodiscard]] std::chrono::steady_clock::time_point now() override {
        return std::chrono::steady_clock::now();
    }
    [[nodiscard]] bool sleepFor(std::chrono::milliseconds duration) override;
    [[nodiscard]] bool stopRequested() const override { return m_stop.stop_requested(); }

private:
    std::stop_token m_stop;
};

// Virtual time for tests: sleeping advances the clock at once.
class VirtualClock final : public Clock {
public:
    [[nodiscard]] std::chrono::steady_clock::time_point now() override { return m_now; }
    [[nodiscard]] bool sleepFor(std::chrono::milliseconds duration) override {
        m_now += duration;
        return true;
    }
    [[nodiscard]] bool stopRequested() const override { return false; }
    void advance(std::chrono::milliseconds duration) { m_now += duration; }

private:
    std::chrono::steady_clock::time_point m_now{std::chrono::hours(1)};
};

} // namespace hwio::sticker
