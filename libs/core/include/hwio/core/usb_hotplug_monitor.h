#pragma once

// USB hot-plug notifications for J-Link auto-detect (plan/features/0078 § Auto-detect watcher,
// step 8b; ADR-0508, ADR-0514): "a USB device with the SEGGER vendor ID 0x1366 arrived", nothing
// else. In libs/core next to IUsbProbeScanner (ADR-0514).
//
//   Linux:   a NETLINK_KOBJECT_UEVENT socket (kernel uevents, no libudev) read through a
//            QSocketNotifier on the owner thread; start() fails when the socket cannot be opened
//            (e.g. a sandbox): the owner then relies on its start / window-activation check.
//   Windows: CM_Register_Notification (GUID_DEVINTERFACE_USB_DEVICE, cfgmgr32); the callback runs
//            on a system thread and only marks the arrival.
//   macOS:   IOKit first-match notification (IOUSBHostDevice, idVendor 0x1366) on a private
//            dispatch queue; devices present at start() are not reported (ADR-0508).
//
// Threading: the monitor is a QObject of its owner thread, which needs an event loop. start(),
// stop() and the destructor run on the owner thread; seggerDeviceArrived() is emitted there.
// Bounded: at most one notification is pending; arrivals while one is pending coalesce into it.
// stop() (and the destructor) is a barrier: after it returns no OS callback runs and no pending
// notification is emitted. Errors of start() are not user errors (log them, do not show them).

#include "hwio/core/result.h"

#include <QObject>

#include <atomic>
#include <cstdint>
#include <memory>

namespace hwio::diag {

// The SEGGER USB vendor ID (number; libs/diag usb_access.h has the sysfs text "1366").
inline constexpr std::uint16_t seggerUsbVendorIdNumeric = 0x1366;

class IUsbHotplugMonitor : public QObject {
    Q_OBJECT

public:
    explicit IUsbHotplugMonitor(QObject* parent = nullptr);
    IUsbHotplugMonitor(const IUsbHotplugMonitor&) = delete;
    IUsbHotplugMonitor& operator=(const IUsbHotplugMonitor&) = delete;
    IUsbHotplugMonitor(IUsbHotplugMonitor&&) = delete;
    IUsbHotplugMonitor& operator=(IUsbHotplugMonitor&&) = delete;
    // Implementations call stop() in their own destructor (the base cannot: the OS part is gone).
    ~IUsbHotplugMonitor() override;

    // Starts listening; already running: nothing. Errors: io.read_failed (notifications are not
    // available here; detail says why). Owner thread.
    [[nodiscard]] Status start();
    // Stops listening and drops a pending notification; not running: nothing. Owner thread.
    void stop() noexcept;
    [[nodiscard]] bool isRunning() const noexcept { return m_running; }

signals:
    // A SEGGER USB device arrived (coalesced). Owner thread.
    void seggerDeviceArrived();

protected:
    // The OS part. startListening() runs only when not listening; stopListening() only after a
    // successful startListening() and returns only when no OS callback runs any more.
    [[nodiscard]] virtual Status startListening() = 0;
    virtual void stopListening() noexcept = 0;
    // Marks an arrival; any thread (OS callbacks), never throws, never touches other Qt objects:
    // queues one call to this object unless one is pending.
    void reportArrival() noexcept;

private:
    void deliver(std::uint64_t generation);

    std::atomic<bool> m_pending{false};
    std::atomic<std::uint64_t> m_generation{0}; // a new one per start() / stop()
    bool m_running = false;                     // owner thread
};

// Linux: netlink uevents, Windows: cfgmgr32, macOS: IOKit; other systems: start() fails. Not
// started, no Qt parent: the returned unique_ptr is the owner; it lives on the calling thread.
[[nodiscard]] std::unique_ptr<IUsbHotplugMonitor> platformUsbHotplugMonitor();

} // namespace hwio::diag
