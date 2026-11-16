// J-Link USB presence: the sysfs scanner (any platform, used on Linux) and the platform factory
// (plan/features/0047, ADR-0370).

#include "hwio/core/usb_probe_scanner.h"

#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "usb_probe_cfgmgr.h"

#include <QCoreApplication>
#include <QString>
#include <QtSystemDetection>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hwio::diag {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view seggerVendor = "1366";

// The first line of a small sysfs attribute, trimmed; nullopt when it cannot be read.
std::optional<std::string> readAttribute(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    std::array<char, maxUsbProbeAttributeBytes> buffer{};
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    std::string_view text(buffer.data(), static_cast<std::size_t>(file.gcount()));
    if (const auto newline = text.find('\n'); newline != std::string_view::npos) {
        text = text.substr(0, newline);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\r' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return std::string(text);
}

class SysfsUsbProbeScanner final : public IUsbProbeScanner {
public:
    explicit SysfsUsbProbeScanner(fs::path sysfsRoot) : m_root(std::move(sysfsRoot)) {}

    [[nodiscard]] Result<std::vector<UsbProbeDevice>> scan() override {
        const fs::path directory = m_root / "bus" / "usb" / "devices";
        std::error_code error;
        fs::directory_iterator it(directory, error);
        if (error) {
            return std::unexpected(
                makeError(ErrorCode::IoReadFailed,
                          std::format("{}: {}", toUtf8(directory), error.message())));
        }
        std::vector<UsbProbeDevice> devices;
        std::size_t inspected = 0;
        for (; it != fs::directory_iterator() && inspected < maxUsbProbeSysfsEntries &&
               devices.size() < maxUsbProbeDevices;
             it.increment(error)) {
            if (error) {
                break;
            }
            ++inspected;
            const fs::path entry = it->path();
            const auto vendor = readAttribute(entry / "idVendor");
            if (!vendor || *vendor != seggerVendor) {
                continue;
            }
            if (!readAttribute(entry / "busnum") || !readAttribute(entry / "devnum")) {
                continue; // an interface entry, not a device
            }
            UsbProbeDevice device;
            device.instanceId = toUtf8(entry.filename()).substr(0, maxUsbProbeIdLength);
            if (const auto product = readAttribute(entry / "idProduct")) {
                device.productId =
                    static_cast<std::uint16_t>(parseUsbNumber(*product, 16, 0xFFFF).value_or(0));
            }
            if (const auto serial = readAttribute(entry / "serial")) {
                device.serialNumber =
                    parseUsbNumber(*serial, 10, std::numeric_limits<std::uint32_t>::max());
            }
            device.driver = UsbProbeDevice::Driver::NotApplicable;
            devices.push_back(std::move(device));
        }
        return devices;
    }

private:
    fs::path m_root;
};

#ifdef Q_OS_MACOS
class UnavailableUsbProbeScanner final : public IUsbProbeScanner {
public:
    [[nodiscard]] Result<std::vector<UsbProbeDevice>> scan() override {
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed, "USB device scan is not available on macOS"));
    }
};
#endif

} // namespace

std::unique_ptr<IUsbProbeScanner> sysfsUsbProbeScanner(fs::path sysfsRoot) {
    return std::make_unique<SysfsUsbProbeScanner>(std::move(sysfsRoot));
}

std::unique_ptr<IUsbProbeScanner> platformUsbProbeScanner() {
#ifdef Q_OS_WIN
    return cfgMgrUsbProbeScanner(platformCfgMgr());
#elifdef Q_OS_MACOS
    return std::make_unique<UnavailableUsbProbeScanner>();
#else
    return sysfsUsbProbeScanner();
#endif
}

namespace {

using Driver = UsbProbeDevice::Driver;

constexpr std::uint32_t cmProblemDisabled = 22; // CM_PROB_DISABLED

bool driverBroken(const UsbProbeDevice& device) {
    return device.driver == Driver::Missing || device.driver == Driver::Problem;
}

// The translated short reason (%1 of the probe.driver_missing cause).
QString shortReason(const UsbProbeDevice& device) {
    if (!device.problemCode) {
        return QCoreApplication::translate("hwio::core", "no driver",
                                           "probe.driver_missing reason");
    }
    if (*device.problemCode == cmProblemDisabled) {
        return QCoreApplication::translate("hwio::core", "driver disabled",
                                           "probe.driver_missing reason");
    }
    return QCoreApplication::translate("hwio::core", "Windows problem code %1",
                                       "probe.driver_missing reason")
        .arg(*device.problemCode);
}

std::string instanceIds(const std::vector<UsbProbeDevice>& devices) {
    std::string ids;
    for (const UsbProbeDevice& device : devices) {
        ids += std::format("{}{}", ids.empty() ? "" : "; ", device.instanceId);
    }
    return ids;
}

} // namespace

Error driverMissingError(const std::vector<UsbProbeDevice>& devices) {
    std::string detail;
    std::optional<QString> reason; // of the first device with a broken driver
    for (const UsbProbeDevice& device : devices) {
        if (!driverBroken(device)) {
            continue;
        }
        if (!reason) {
            reason = shortReason(device);
        }
        detail += std::format("{}{} ({})", detail.empty() ? "" : "; ", device.instanceId,
                              device.driverDetail);
    }
    Error error = makeError(ErrorCode::ProbeDriverMissing, std::move(detail));
    if (reason) {
        error.cause = QCoreApplication::translate(
                          "hwio::core",
                          "The J-Link USB driver was not installed with the J-Link Software, or "
                          "Windows reports a problem with it (%1).",
                          "probe.driver_missing cause with the reason")
                          .arg(*reason)
                          .toStdString();
    }
    return error;
}

Error noProbeError(const Result<std::vector<UsbProbeDevice>>& scan) {
    if (!scan) {
        return makeError(ErrorCode::ProbeNotFound);
    }
    const std::vector<UsbProbeDevice>& devices = *scan;
    if (devices.empty()) {
        Error error = makeError(ErrorCode::ProbeNotFound);
        error.suggestion +=
            " " + QCoreApplication::translate("hwio::core",
                                              "Use a cable that carries data and plug the J-Link "
                                              "directly into the computer.",
                                              "probe.not_found suggestion, no USB device")
                      .toStdString();
        return error;
    }
    const bool anyWorking = std::ranges::any_of(
        devices, [](const UsbProbeDevice& device) { return device.driver == Driver::Working; });
    if (!anyWorking && std::ranges::any_of(devices, driverBroken)) {
        return driverMissingError(devices);
    }
    Error error = makeError(ErrorCode::ProbeNotFound, instanceIds(devices));
    error.cause =
        QCoreApplication::translate(
            "hwio::core", "The J-Link is connected, but the J-Link Software does not list it.",
            "probe.not_found cause, device connected")
            .toStdString();
    error.suggestion = QCoreApplication::translate(
                           "hwio::core",
                           "Close other programs that use the J-Link, unplug it and plug it "
                           "in again. If it stays, check it with SEGGER J-Link Commander.",
                           "probe.not_found suggestion, device connected")
                           .toStdString();
    return error;
}

} // namespace hwio::diag
