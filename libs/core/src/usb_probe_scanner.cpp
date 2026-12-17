// J-Link USB presence: the sysfs scanner (any platform, used on Linux) and the platform factory
// (plan/features/0047, ADR-0370).

#include "hwio/core/usb_probe_scanner.h"

#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "usb_probe_cfgmgr.h"

#include <QString>
#include <QStringLiteral>
#include <QtSystemDetection>
#include <QtTranslation>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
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

// A translatable text with its disambiguation (QT_TRANSLATE_NOOP3).
struct SourceText {
    const char* source;
    const char* comment;
};

// The text in the UI language and in English (plan 0050, ADR-0374), context "hwio::core".
LocalizedText coreText(SourceText text, std::initializer_list<TextArg> args = {}) {
    return localizedText("hwio::core", text.source, args, text.comment);
}

// The short reason (%1 of the probe.driver_missing cause).
LocalizedText shortReason(const UsbProbeDevice& device) {
    if (!device.problemCode) {
        return coreText(
            QT_TRANSLATE_NOOP3("hwio::core", "no driver", "probe.driver_missing reason"));
    }
    if (*device.problemCode == cmProblemDisabled) {
        return coreText(
            QT_TRANSLATE_NOOP3("hwio::core", "driver disabled", "probe.driver_missing reason"));
    }
    return coreText(
        QT_TRANSLATE_NOOP3("hwio::core", "Windows problem code %1", "probe.driver_missing reason"),
        {*device.problemCode});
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
    std::optional<LocalizedText> reason; // of the first device with a broken driver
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
        setText(error, ErrorText::Cause,
                coreText(QT_TRANSLATE_NOOP3("hwio::core",
                                            "The J-Link USB driver was not installed with the "
                                            "J-Link Software, or Windows reports a problem with "
                                            "it (%1).",
                                            "probe.driver_missing cause with the reason"),
                         {*reason}));
    }
    return error;
}

Error serialNotConnectedError(std::uint32_t serialNumber, std::span<const std::uint32_t> connected,
                              std::string detail) {
    QString list;
    for (const std::uint32_t serial : connected | std::views::take(maxListedSerialNumbers)) {
        if (!list.isEmpty()) {
            list += QStringLiteral(", ");
        }
        list += QString::number(serial);
    }
    if (connected.size() > maxListedSerialNumbers) {
        list += QStringLiteral(", …");
    }
    Error error = makeError(ErrorCode::ProbeNotFound, std::move(detail));
    setText(
        error, ErrorText::Message,
        coreText(QT_TRANSLATE_NOOP3("hwio::core", "No J-Link with serial number %1 is connected.",
                                    "probe.not_found message, other J-Links connected"),
                 {serialNumber}));
    setText(error, ErrorText::Cause,
            coreText(QT_TRANSLATE_NOOP3("hwio::core", "Connected J-Links: %1.",
                                        "probe.not_found cause, other J-Links connected"),
                     {list}));
    setText(error, ErrorText::Suggestion,
            coreText(QT_TRANSLATE_NOOP3(
                         "hwio::core", "Use one of these serial numbers, or connect the J-Link %1.",
                         "probe.not_found suggestion, other J-Links connected"),
                     {serialNumber}));
    return error;
}

Error noProbeError(const Result<std::vector<UsbProbeDevice>>& scan) {
    if (!scan) {
        return makeError(ErrorCode::ProbeNotFound);
    }
    const std::vector<UsbProbeDevice>& devices = *scan;
    if (devices.empty()) {
        Error error = makeError(ErrorCode::ProbeNotFound);
        const LocalizedText hint = coreText(QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Use a cable that carries data and plug the J-Link directly into the computer.",
            "probe.not_found suggestion, no USB device"));
        const LocalizedText suggestion = textOf(error, ErrorText::Suggestion);
        setText(error, ErrorText::Suggestion,
                LocalizedText{.translated = suggestion.translated + u' ' + hint.translated,
                              .english = suggestion.english + u' ' + hint.english});
        return error;
    }
    const bool anyWorking = std::ranges::any_of(
        devices, [](const UsbProbeDevice& device) { return device.driver == Driver::Working; });
    if (!anyWorking && std::ranges::any_of(devices, driverBroken)) {
        return driverMissingError(devices);
    }
    Error error = makeError(ErrorCode::ProbeNotFound, instanceIds(devices));
    setText(error, ErrorText::Cause,
            coreText(QT_TRANSLATE_NOOP3(
                "hwio::core", "The J-Link is connected, but the J-Link Software does not list it.",
                "probe.not_found cause, device connected")));
    setText(error, ErrorText::Suggestion,
            coreText(QT_TRANSLATE_NOOP3(
                "hwio::core",
                "Close other programs that use the J-Link, unplug it and plug it in again. If it "
                "stays, check it with SEGGER J-Link Commander.",
                "probe.not_found suggestion, device connected")));
    return error;
}

} // namespace hwio::diag
