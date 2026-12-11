// The macOS USB hot-plug monitor: an IOKit first-match notification for IOUSBHostDevice with
// idVendor 0x1366 on an IONotificationPort served by a private serial dispatch queue, so no run
// loop is needed on the owner thread (plan/features/0078 step 8b, ADR-0508, ADR-0514). macOS only;
// links the IOKit and CoreFoundation system frameworks.
//
// The handler runs on the private queue: it drains the iterator (which re-arms the notification)
// and calls reportArrival() (an atomic flag and a queued call; no Qt object is touched, nothing
// throws). stopListening() destroys the port and the iterator on the queue itself
// (dispatch_sync_f), so no handler runs after it returns. Devices present at start() are drained
// without a notification (a probe plugged in before the start is not "arrived", ADR-0508).

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "usb_hotplug_match.h"

#include <QLoggingCategory>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <cstdint>
#include <dispatch/dispatch.h>
#include <expected>
#include <format>
#include <mach/mach.h>
#include <memory>
#include <string>

namespace hwio::diag {

namespace {

// IO_OBJECT_NULL without its C-style cast (-Wold-style-cast).
constexpr io_object_t noObject = 0;

// Releases every object of `iterator`; true when there was at least one. This also re-arms the
// notification.
bool drain(io_iterator_t iterator) noexcept {
    bool any = false;
    while (const io_object_t object = IOIteratorNext(iterator)) {
        IOObjectRelease(object);
        any = true;
    }
    return any;
}

class IoKitUsbHotplugMonitor final : public IUsbHotplugMonitor {
public:
    IoKitUsbHotplugMonitor() = default;
    IoKitUsbHotplugMonitor(const IoKitUsbHotplugMonitor&) = delete;
    IoKitUsbHotplugMonitor& operator=(const IoKitUsbHotplugMonitor&) = delete;
    IoKitUsbHotplugMonitor(IoKitUsbHotplugMonitor&&) = delete;
    IoKitUsbHotplugMonitor& operator=(IoKitUsbHotplugMonitor&&) = delete;
    ~IoKitUsbHotplugMonitor() override { stop(); }

protected:
    [[nodiscard]] Status startListening() override {
        const IoKitUsbMatching parameters = seggerIoKitMatching();
        const std::string className(parameters.className);
        CFMutableDictionaryRef matching = IOServiceMatching(className.c_str());
        if (matching == nullptr) {
            return failure("IOServiceMatching", KERN_FAILURE);
        }
        const std::int32_t vendor = parameters.vendorId;
        CFNumberRef vendorNumber =
            CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &vendor);
        const std::string vendorKey(parameters.vendorKey);
        CFStringRef key = CFStringCreateWithCString(kCFAllocatorDefault, vendorKey.c_str(),
                                                    kCFStringEncodingASCII);
        if (vendorNumber == nullptr || key == nullptr) {
            if (vendorNumber != nullptr) {
                CFRelease(vendorNumber);
            }
            if (key != nullptr) {
                CFRelease(key);
            }
            CFRelease(matching);
            return failure("CFNumberCreate", KERN_RESOURCE_SHORTAGE);
        }
        CFDictionarySetValue(matching, key, vendorNumber);
        CFRelease(key);
        CFRelease(vendorNumber);

        m_queue = dispatch_queue_create("com.hardwario.monitor.usb-hotplug", DISPATCH_QUEUE_SERIAL);
        m_port = IONotificationPortCreate(kIOMainPortDefault);
        if (m_queue == nullptr || m_port == nullptr) {
            CFRelease(matching);
            release();
            return failure("IONotificationPortCreate", KERN_RESOURCE_SHORTAGE);
        }
        IONotificationPortSetDispatchQueue(m_port, m_queue);
        // Consumes one reference of `matching`.
        const kern_return_t result = IOServiceAddMatchingNotification(
            m_port, kIOFirstMatchNotification, matching, &onMatched, this, &m_iterator);
        if (result != KERN_SUCCESS) {
            release();
            return failure("IOServiceAddMatchingNotification", result);
        }
        // Arm the notification on the queue (the only thread that touches the iterator from now
        // on); the devices already present are not reported.
        dispatch_sync_f(m_queue, this, [](void* context) {
            drain(static_cast<IoKitUsbHotplugMonitor*>(context)->m_iterator);
        });
        return {};
    }

    void stopListening() noexcept override { release(); }

private:
    static void onMatched(void* context, io_iterator_t iterator) noexcept {
        auto* const self = static_cast<IoKitUsbHotplugMonitor*>(context);
        if (drain(iterator)) {
            self->reportArrival();
        }
    }

    static Status failure(const char* call, kern_return_t result) {
        qCDebug(log::lcCore) << "USB hot-plug notifications are not available:" << call << result;
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed, std::format("{}: kern_return_t {}", call, result)));
    }

    // Destroys the port and the iterator on the queue (no handler runs after this), then the
    // queue. Owner thread.
    void release() noexcept {
        if (m_queue != nullptr) {
            dispatch_sync_f(m_queue, this, [](void* context) {
                auto* const self = static_cast<IoKitUsbHotplugMonitor*>(context);
                if (self->m_iterator != noObject) {
                    IOObjectRelease(self->m_iterator);
                    self->m_iterator = noObject;
                }
                if (self->m_port != nullptr) {
                    IONotificationPortDestroy(self->m_port);
                    self->m_port = nullptr;
                }
            });
            // A handler enqueued before the port was destroyed has run by now (serial queue).
            dispatch_sync_f(m_queue, nullptr, [](void* /*context*/) {});
            dispatch_release(m_queue);
            m_queue = nullptr;
        } else if (m_port != nullptr) {
            IONotificationPortDestroy(m_port);
            m_port = nullptr;
        }
    }

    dispatch_queue_t m_queue = nullptr;
    IONotificationPortRef m_port = nullptr;
    io_iterator_t m_iterator = noObject; // the queue only, once armed
};

} // namespace

std::unique_ptr<IUsbHotplugMonitor> platformUsbHotplugMonitor() {
    return std::make_unique<IoKitUsbHotplugMonitor>();
}

} // namespace hwio::diag
