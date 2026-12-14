// The macOS USB hot-plug monitor: an IOKit first-match notification for IOUSBHostDevice on an
// IONotificationPort served by a private serial dispatch queue, so no run loop is needed on the
// owner thread (plan/features/0078 step 8b, ADR-0508, ADR-0514). macOS only; links the IOKit and
// CoreFoundation system frameworks.
//
// The matching dictionary names the class only (a vendor ID in it may never match a device
// class, Apple's USB matching rules); the handler runs on the private queue, drains the iterator
// (which re-arms the notification), reads the idVendor property of each matched device and calls
// reportArrival() (an atomic flag and a queued call; no Qt object is touched, nothing throws)
// when one of them is a SEGGER device. stopListening() destroys the port and the iterator on the
// queue itself (dispatch_sync_f), so no handler runs after it returns. Devices present at start()
// are drained without a notification (a probe plugged in before the start is not "arrived",
// ADR-0508).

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
#include <optional>
#include <string>

namespace hwio::diag {

namespace {

// IO_OBJECT_NULL without its C-style cast (-Wold-style-cast).
constexpr io_object_t noObject = 0;

// Releases every object of `iterator` without looking at it (the devices present at start()).
// This also arms the notification.
void drain(io_iterator_t iterator) noexcept {
    while (const io_object_t object = IOIteratorNext(iterator)) {
        IOObjectRelease(object);
    }
}

// The USB vendor ID of a matched device (its `key` property, a CFNumber); nullopt when it has
// none. Queue thread.
std::optional<std::uint32_t> vendorOf(io_service_t service, CFStringRef key) noexcept {
    // Create rule: the property is released below.
    const CFTypeRef property =
        IORegistryEntryCreateCFProperty(service, key, kCFAllocatorDefault, 0);
    if (property == nullptr) {
        return std::nullopt;
    }
    std::optional<std::uint32_t> vendor;
    if (CFGetTypeID(property) == CFNumberGetTypeID()) {
        std::int32_t value = 0;
        if (CFNumberGetValue(static_cast<CFNumberRef>(property), kCFNumberSInt32Type, &value) !=
                0 &&
            value >= 0) {
            vendor = static_cast<std::uint32_t>(value);
        }
    }
    CFRelease(property);
    return vendor;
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
        // Read by the handler on the queue; released by release() after the queue is drained.
        const std::string vendorKey(parameters.vendorKey);
        m_vendorKey = CFStringCreateWithCString(kCFAllocatorDefault, vendorKey.c_str(),
                                                kCFStringEncodingASCII);
        if (m_vendorKey == nullptr) {
            CFRelease(matching);
            return failure("CFStringCreateWithCString", KERN_RESOURCE_SHORTAGE);
        }

        m_queue = dispatch_queue_create("com.hardwario.monitor.usb-hotplug", DISPATCH_QUEUE_SERIAL);
        m_port = IONotificationPortCreate(kIOMainPortDefault);
        if (m_queue == nullptr || m_port == nullptr) {
            CFRelease(matching);
            release();
            return failure(m_queue == nullptr ? "dispatch_queue_create"
                                              : "IONotificationPortCreate",
                           KERN_RESOURCE_SHORTAGE);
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
        // Every object is taken from the iterator (this re-arms the notification) and released.
        bool segger = false;
        while (const io_object_t service = IOIteratorNext(iterator)) {
            if (!segger) {
                const std::optional<std::uint32_t> vendor = vendorOf(service, self->m_vendorKey);
                segger = vendor && isSeggerVendor(*vendor);
            }
            IOObjectRelease(service);
        }
        if (segger) {
            self->reportArrival();
        }
    }

    [[nodiscard]] static Status failure(const char* call, kern_return_t result) {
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
        if (m_vendorKey != nullptr) { // no handler runs any more
            CFRelease(m_vendorKey);
            m_vendorKey = nullptr;
        }
    }

    dispatch_queue_t m_queue = nullptr;
    IONotificationPortRef m_port = nullptr;
    io_iterator_t m_iterator = noObject; // the queue only, once armed
    CFStringRef m_vendorKey = nullptr;   // owned (Create rule); read-only while the queue runs
};

} // namespace

std::unique_ptr<IUsbHotplugMonitor> platformUsbHotplugMonitor() {
    return std::make_unique<IoKitUsbHotplugMonitor>();
}

} // namespace hwio::diag
