#pragma once

// PasskeyRequests - the passkey requests of a pairing agent waiting for the user's answer (plan
// 0069 F1b, ADR-0471). Platform neutral: QtBleApi uses it for the Linux BluezAgent's delayed
// D-Bus replies, FakeBleApi for its scripted requests, so both run the same flow.
//
// add() files a request with its reply function and gives it an id (process-unique, never 0);
// answer() calls the reply once with the passkey, cancel() / the timeout / the destructor with
// nullopt (the agent then answers org.bluez.Error.Canceled). At most maxPending requests wait
// (more are answered with nullopt at once); unanswered ones expire after the timeout, reported
// through the `expired` callback (from the event loop, so the owner may call its listener).
//
// The outcome of the last request per device (answered with a value, or cancelled) is kept until
// forget(), so that a failing pairing can tell "wrong passkey" or "cancelled" from "no agent"
// (bounded: maxOutcomes devices, oldest dropped). The passkey itself is never stored beyond the
// reply call and never logged (ADR-0186).
//
// Thread safety: one thread (the BLE thread); the timer lives there.

#include "hwio/hw/ble/types.h"

#include <QTimer>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace hwio::ble::detail {

enum class PasskeyOutcome : std::uint8_t { None, Answered, Cancelled };

class PasskeyRequests {
public:
    static constexpr std::size_t maxPending = 4;
    static constexpr std::size_t maxOutcomes = 16;
    static constexpr std::chrono::milliseconds checkInterval{250};

    using Reply = std::function<void(std::optional<std::uint32_t> passkey)>;
    using Expired = std::function<void(const BleDeviceId& device, std::uint64_t request)>;

    explicit PasskeyRequests(Expired expired, std::chrono::milliseconds timeout = passkeyTimeout);
    ~PasskeyRequests(); // every waiting request is answered with nullopt
    PasskeyRequests(const PasskeyRequests&) = delete;
    PasskeyRequests& operator=(const PasskeyRequests&) = delete;
    PasskeyRequests(PasskeyRequests&&) = delete;
    PasskeyRequests& operator=(PasskeyRequests&&) = delete;

    // The id of the new request; nullopt when maxPending wait already (`reply` got nullopt).
    [[nodiscard]] std::optional<std::uint64_t> add(BleDeviceId device, Reply reply);
    // Answers the request (nullopt = cancel; a value above maxPasskey cancels too). False when
    // there is no such request (answered, cancelled or expired before).
    bool answer(const BleDeviceId& device, std::uint64_t request,
                std::optional<std::uint32_t> passkey);
    // Cancels the waiting requests of `device` (nullopt: all); returns them (device, id).
    std::vector<std::pair<BleDeviceId, std::uint64_t>>
    cancel(const std::optional<BleDeviceId>& device);

    [[nodiscard]] PasskeyOutcome outcome(const BleDeviceId& device) const;
    void forget(const BleDeviceId& device);
    [[nodiscard]] bool waiting(const BleDeviceId& device) const;
    [[nodiscard]] std::size_t size() const noexcept { return m_pending.size(); }

private:
    struct Pending {
        BleDeviceId device;
        std::uint64_t id = 0;
        Reply reply;
        std::chrono::steady_clock::time_point deadline;
    };

    void setOutcome(const BleDeviceId& device, PasskeyOutcome outcome);
    void checkDeadlines();

    Expired m_expired;
    std::chrono::milliseconds m_timeout;
    std::vector<Pending> m_pending;                                // <= maxPending
    std::deque<std::pair<BleDeviceId, PasskeyOutcome>> m_outcomes; // <= maxOutcomes
    QTimer m_timer;
};

} // namespace hwio::ble::detail
