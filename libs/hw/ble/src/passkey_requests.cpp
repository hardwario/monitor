#include "passkey_requests.h"

#include "hwio/core/json.h"
#include "hwio/core/log.h"
#include "hwio/hw/ble/types.h"

#include <QLoggingCategory>
#include <QObject>
#include <QTimer>
#include <QtLogging>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace hwio::ble::detail {

namespace {

// Process-unique request ids (several IBleApi objects may exist in tests).
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): a process-wide counter
std::atomic<std::uint64_t> nextRequestId{1};

} // namespace

PasskeyRequests::PasskeyRequests(Expired expired, std::chrono::milliseconds timeout)
    : m_expired(std::move(expired)), m_timeout(timeout) {
    m_timer.setInterval(std::min(checkInterval, std::max(m_timeout, std::chrono::milliseconds(1))));
    QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] { checkDeadlines(); });
}

PasskeyRequests::~PasskeyRequests() {
    m_timer.stop();
    for (Pending& pending : std::exchange(m_pending, {})) {
        if (pending.reply) {
            pending.reply(std::nullopt);
        }
    }
}

std::optional<std::uint64_t> PasskeyRequests::add(BleDeviceId device, Reply reply) {
    if (m_pending.size() >= maxPending) {
        qCWarning(log::lcBle) << "Passkey request of" << toQString(device)
                              << "cancelled:" << maxPending << "requests wait already";
        if (reply) {
            reply(std::nullopt);
        }
        return std::nullopt;
    }
    const std::uint64_t id = nextRequestId.fetch_add(1);
    setOutcome(device, PasskeyOutcome::None);
    m_pending.push_back(Pending{.device = std::move(device),
                                .id = id,
                                .reply = std::move(reply),
                                .deadline = std::chrono::steady_clock::now() + m_timeout});
    if (!m_timer.isActive()) {
        m_timer.start();
    }
    return id;
}

bool PasskeyRequests::answer(const BleDeviceId& device, std::uint64_t request,
                             std::optional<std::uint32_t> passkey) {
    const auto it = std::ranges::find_if(m_pending, [&](const Pending& pending) {
        return pending.id == request && sameDeviceId(pending.device, device);
    });
    if (it == m_pending.end()) {
        return false;
    }
    Pending pending = std::move(*it);
    m_pending.erase(it);
    if (m_pending.empty()) {
        m_timer.stop();
    }
    if (passkey && *passkey > maxPasskey) {
        passkey.reset();
    }
    // ADR-0186: the value is not logged.
    qCInfo(log::lcBle).noquote() << "Passkey request" << request << "of"
                                 << toQString(pending.device)
                                 << (passkey ? "answered (passkey=<redacted>)" : "cancelled");
    setOutcome(pending.device, passkey ? PasskeyOutcome::Answered : PasskeyOutcome::Cancelled);
    if (pending.reply) {
        pending.reply(passkey);
    }
    return true;
}

std::vector<std::pair<BleDeviceId, std::uint64_t>>
PasskeyRequests::cancel(const std::optional<BleDeviceId>& device) {
    std::vector<Pending> cancelled;
    std::erase_if(m_pending, [&](Pending& pending) {
        if (device && !sameDeviceId(pending.device, *device)) {
            return false;
        }
        cancelled.push_back(std::move(pending));
        return true;
    });
    if (m_pending.empty()) {
        m_timer.stop();
    }
    std::vector<std::pair<BleDeviceId, std::uint64_t>> result;
    for (Pending& pending : cancelled) {
        setOutcome(pending.device, PasskeyOutcome::Cancelled);
        if (pending.reply) {
            pending.reply(std::nullopt);
        }
        result.emplace_back(std::move(pending.device), pending.id);
    }
    return result;
}

void PasskeyRequests::checkDeadlines() {
    const auto now = std::chrono::steady_clock::now();
    std::vector<Pending> expired;
    std::erase_if(m_pending, [&](Pending& pending) {
        if (pending.deadline > now) {
            return false;
        }
        expired.push_back(std::move(pending));
        return true;
    });
    if (m_pending.empty()) {
        m_timer.stop();
    }
    for (Pending& pending : expired) {
        qCInfo(log::lcBle).noquote()
            << "Passkey request" << pending.id << "of" << toQString(pending.device)
            << "not answered within" << m_timeout.count() << "ms";
        setOutcome(pending.device, PasskeyOutcome::Cancelled);
        if (pending.reply) {
            pending.reply(std::nullopt);
        }
        if (m_expired) {
            m_expired(pending.device, pending.id);
        }
    }
}

PasskeyOutcome PasskeyRequests::outcome(const BleDeviceId& device) const {
    const auto it = std::ranges::find_if(
        m_outcomes, [&](const auto& entry) { return sameDeviceId(entry.first, device); });
    return it == m_outcomes.end() ? PasskeyOutcome::None : it->second;
}

void PasskeyRequests::forget(const BleDeviceId& device) {
    std::erase_if(m_outcomes, [&](const auto& entry) { return sameDeviceId(entry.first, device); });
}

bool PasskeyRequests::waiting(const BleDeviceId& device) const {
    return std::ranges::any_of(
        m_pending, [&](const Pending& pending) { return sameDeviceId(pending.device, device); });
}

void PasskeyRequests::setOutcome(const BleDeviceId& device, PasskeyOutcome outcome) {
    forget(device);
    if (m_outcomes.size() >= maxOutcomes) {
        m_outcomes.pop_front();
    }
    m_outcomes.emplace_back(device, outcome);
}

} // namespace hwio::ble::detail
