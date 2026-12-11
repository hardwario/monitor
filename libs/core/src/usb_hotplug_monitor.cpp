// The coalescing core of the USB hot-plug monitor, shared by every implementation and the fake
// (plan/features/0078 step 8b, ADR-0508, ADR-0514).

#include "hwio/core/usb_hotplug_monitor.h"

#include "hwio/core/result.h"

#include <QMetaObject>
#include <QObject>
#include <Qt>
#include <QtCore/qtmetamacros.h>

#include <cstdint>

namespace hwio::diag {

IUsbHotplugMonitor::IUsbHotplugMonitor(QObject* parent) : QObject(parent) {}

IUsbHotplugMonitor::~IUsbHotplugMonitor() = default;

Status IUsbHotplugMonitor::start() {
    if (m_running) {
        return {};
    }
    // A notification queued by an earlier run is not delivered (its generation is old).
    m_generation.fetch_add(1);
    m_pending.store(false);
    if (Status started = startListening(); !started) {
        return started;
    }
    m_running = true;
    return {};
}

void IUsbHotplugMonitor::stop() noexcept {
    if (!m_running) {
        return;
    }
    stopListening(); // no OS callback runs after this
    m_running = false;
    m_generation.fetch_add(1);
    m_pending.store(false);
}

void IUsbHotplugMonitor::reportArrival() noexcept {
    if (m_pending.exchange(true)) {
        return; // coalesced into the pending one
    }
    const std::uint64_t generation = m_generation.load();
    // Thread-safe: posts an event to this object's thread. If the object is destroyed first,
    // Qt drops the event (the implementation's stop() has made sure no callback still runs).
    QMetaObject::invokeMethod(
        this, [this, generation] { deliver(generation); }, Qt::QueuedConnection);
}

void IUsbHotplugMonitor::deliver(std::uint64_t generation) {
    if (!m_running || generation != m_generation.load()) {
        return; // stopped (or restarted) since the arrival
    }
    m_pending.store(false);
    emit seggerDeviceArrived();
}

} // namespace hwio::diag
