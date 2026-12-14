// The Windows USB hot-plug monitor: CM_Register_Notification for GUID_DEVINTERFACE_USB_DEVICE
// (cfgmgr32, already linked for the USB scan, ADR-0370; plan/features/0078 step 8b, ADR-0508,
// ADR-0514). Windows only.
//
// The callback runs on a system thread: it reads the symbolic link in place (no allocation, no
// conversion), and on a SEGGER device only calls reportArrival() (an atomic flag and a queued
// call; no Qt object is touched, nothing throws). CM_Unregister_Notification in stopListening()
// waits for callbacks in progress, so none runs after stop(); it is never called from the
// callback itself (that would deadlock).

#include <windows.h>
// <windows.h> must come first: <cfgmgr32.h> needs its types, and <initguid.h> before <usbiodef.h>
// defines GUID_DEVINTERFACE_USB_DEVICE. This comment ends the include block, so clang-format
// (IncludeBlocks: Regroup) does not sort it below.
#include <cfgmgr32.h>
#include <initguid.h>
// <initguid.h> must precede <usbiodef.h> (it makes DEFINE_GUID define the GUID).
#include <usbiodef.h>
// End of the order-dependent Windows headers.
#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "usb_hotplug_match.h"

#include <QLoggingCategory>

#include <algorithm>
#include <cstddef>
#include <cwchar>
#include <expected>
#include <format>
#include <memory>
#include <string_view>

namespace hwio::diag {

namespace {

class CfgMgrUsbHotplugMonitor final : public IUsbHotplugMonitor {
public:
    CfgMgrUsbHotplugMonitor() = default;
    CfgMgrUsbHotplugMonitor(const CfgMgrUsbHotplugMonitor&) = delete;
    CfgMgrUsbHotplugMonitor& operator=(const CfgMgrUsbHotplugMonitor&) = delete;
    CfgMgrUsbHotplugMonitor(CfgMgrUsbHotplugMonitor&&) = delete;
    CfgMgrUsbHotplugMonitor& operator=(CfgMgrUsbHotplugMonitor&&) = delete;
    ~CfgMgrUsbHotplugMonitor() override { stop(); }

protected:
    [[nodiscard]] Status startListening() override {
        CM_NOTIFY_FILTER filter{};
        filter.cbSize = sizeof(filter);
        filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
        filter.u.DeviceInterface.ClassGuid = GUID_DEVINTERFACE_USB_DEVICE; // NOLINT(*-union-access)
        HCMNOTIFICATION handle = nullptr;
        // `this` is the callback's context: it outlives the registration (stop() in the
        // destructor unregisters first).
        const CONFIGRET result = CM_Register_Notification(&filter, this, &callback, &handle);
        if (result != CR_SUCCESS) {
            qCDebug(log::lcCore) << "USB hot-plug notifications are not available: CONFIGRET"
                                 << static_cast<unsigned long>(result);
            return std::unexpected(makeError(ErrorCode::IoReadFailed,
                                             std::format("CM_Register_Notification: CONFIGRET {}",
                                                         static_cast<unsigned long>(result))));
        }
        m_handle = handle;
        return {};
    }

    void stopListening() noexcept override {
        if (m_handle != nullptr) {
            CM_Unregister_Notification(m_handle); // waits for callbacks in progress
            m_handle = nullptr;
        }
    }

private:
    static DWORD CALLBACK callback(HCMNOTIFICATION /*notification*/, PVOID context,
                                   CM_NOTIFY_ACTION action, PCM_NOTIFY_EVENT_DATA data,
                                   DWORD dataSize) noexcept {
        if (action != CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL || context == nullptr ||
            data == nullptr || data->FilterType != CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE) {
            return ERROR_SUCCESS;
        }
        // The link is NUL-terminated within dataSize bytes; read at most that and
        // maxSymbolicLinkChars characters.
        constexpr std::size_t linkOffset =
            offsetof(CM_NOTIFY_EVENT_DATA, u.DeviceInterface.SymbolicLink);
        if (dataSize <= linkOffset) {
            return ERROR_SUCCESS;
        }
        const std::size_t available = (dataSize - linkOffset) / sizeof(WCHAR);
        const wchar_t* const link = data->u.DeviceInterface.SymbolicLink; // NOLINT(*-union-access)
        const std::size_t length = wcsnlen(link, std::min(available, maxSymbolicLinkChars));
        if (isSeggerDeviceInterfaceLink(std::wstring_view(link, length))) {
            static_cast<CfgMgrUsbHotplugMonitor*>(context)->reportArrival();
        }
        return ERROR_SUCCESS;
    }

    HCMNOTIFICATION m_handle = nullptr; // owner thread
};

} // namespace

std::unique_ptr<IUsbHotplugMonitor> platformUsbHotplugMonitor() {
    return std::make_unique<CfgMgrUsbHotplugMonitor>();
}

} // namespace hwio::diag
