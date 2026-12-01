#pragma once

// Internal: the Windows Configuration Manager calls the J-Link USB scan needs, behind a thin
// interface (ICfgMgr), and the platform-independent classification of SEGGER device nodes into
// physical probes (plan/features/0047 A2, ADR-0370). The classification is unit-tested on every
// platform with a fake ICfgMgr; the real ICfgMgr (cfgmgr32) exists on Windows only.

#include "hwio/core/result.h"
#include "hwio/core/usb_probe_scanner.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::diag {

// Generic Windows services that are not evidence of a J-Link driver (the composite parent and
// the VCOM interface start even when the J-Link interface has no driver; so do the mass-storage
// and HID interfaces of some models). WinUSB is not generic: some J-Links use it as their driver.
inline constexpr std::array<std::string_view, 4> genericUsbServices = {"usbccgp", "usbser",
                                                                       "usbstor", "hidusb"};

inline constexpr std::uint32_t cmProblemNotConfigured = 1;  // CM_PROB_NOT_CONFIGURED
inline constexpr std::uint32_t cmProblemFailedInstall = 28; // CM_PROB_FAILED_INSTALL

// An unsigned number in `base` (10 or 16) that fits `maximum`; nullopt for empty or other text.
[[nodiscard]] std::optional<std::uint32_t> parseUsbNumber(std::string_view text, unsigned base,
                                                          std::uint32_t maximum);

struct CfgMgrNodeStatus {
    bool started = false;      // DN_STARTED
    std::uint32_t problem = 0; // CM_PROB_*; 0 = none
};

// IDs are UTF-8 (converted from the wide-character API by the real implementation).
class ICfgMgr {
public:
    ICfgMgr() = default;
    ICfgMgr(const ICfgMgr&) = delete;
    ICfgMgr& operator=(const ICfgMgr&) = delete;
    ICfgMgr(ICfgMgr&&) = delete;
    ICfgMgr& operator=(ICfgMgr&&) = delete;
    virtual ~ICfgMgr() = default;
    // Present device instance IDs with the enumerator "USB". Errors: io.read_failed.
    [[nodiscard]] virtual Result<std::vector<std::string>> presentUsbDeviceIds() = 0;
    // nullopt when the node cannot be located (e.g. removed in the meantime).
    [[nodiscard]] virtual std::optional<CfgMgrNodeStatus> status(const std::string& id) = 0;
    // The bound service (CM_DRP_SERVICE); nullopt when none.
    [[nodiscard]] virtual std::optional<std::string> service(const std::string& id) = 0;
    // The parent's device instance ID; nullopt when it cannot be read.
    [[nodiscard]] virtual std::optional<std::string> parentId(const std::string& id) = 0;
};

// Classifies the SEGGER nodes listed by `cfgMgr` (at most maxUsbProbeDevices probes, IDs truncated
// to maxUsbProbeIdLength characters): one UsbProbeDevice per physical probe.
[[nodiscard]] Result<std::vector<UsbProbeDevice>> scanCfgMgr(ICfgMgr& cfgMgr);

// A scanner over `cfgMgr` (owned).
[[nodiscard]] std::unique_ptr<IUsbProbeScanner>
cfgMgrUsbProbeScanner(std::unique_ptr<ICfgMgr> cfgMgr);

#ifdef _WIN32
// The cfgmgr32 implementation (usb_probe_scanner_win.cpp).
[[nodiscard]] std::unique_ptr<ICfgMgr> platformCfgMgr();
#endif

} // namespace hwio::diag
