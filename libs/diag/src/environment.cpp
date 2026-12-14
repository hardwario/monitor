// The environment checks (plan/features/0007 § Check list texts, ADR-0068, ADR-0072, ADR-0073).

#include "hwio/diag/environment.h"

#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/core/usb_probe_scanner.h"
#include "hwio/crypto/crypto_library.h"
#include "hwio/device/nfc_backend.h"
#include "hwio/device/probe_lock.h"
#include "hwio/device/probe_tools.h"
#include "hwio/device/session_registry.h"
#include "hwio/diag/check.h"
#include "hwio/diag/process_scan.h"
#include "hwio/diag/usb_access.h"
#include "hwio/hw/ble/ble_host.h"
#include "hwio/hw/ble/types.h"
#include "hwio/hw/jlink/jlink_library.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/jlink/probe_enumerator.h"
#include "hwio/hw/jlink/types.h"
#include "hwio/hw/nrfutil/nrfutil.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryFile>
#include <QtContainerFwd>
#include <QtSystemDetection>
#include <QtTranslation>
#include <QtTypes>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hwio::diag {

namespace {

namespace fs = std::filesystem;
using std::chrono::milliseconds;

// Titles (context "hwio::diag"; plan/features/0007 § Check list texts).
const char* const jlinkTitle = QT_TRANSLATE_NOOP("hwio::diag", "J-Link Software");
// Plan 0078 (ADR-0508): found on disk and plugged in, without loading the library.
const char* const presenceTitle = QT_TRANSLATE_NOOP("hwio::diag", "J-Link detection");
const char* const nrfUtilTitle = QT_TRANSLATE_NOOP("hwio::diag", "nRF Util");
const char* const usbTitle = QT_TRANSLATE_NOOP("hwio::diag", "USB access to J-Link");
const char* const usbDriverTitle = QT_TRANSLATE_NOOP("hwio::diag", "J-Link USB driver");
const char* const holdersTitle = QT_TRANSLATE_NOOP("hwio::diag", "Other programs using J-Link");
const char* const probesTitle = QT_TRANSLATE_NOOP("hwio::diag", "J-Link probes");
const char* const bluetoothTitle = QT_TRANSLATE_NOOP("hwio::diag", "Bluetooth");

// The `bluetooth` check's wait for the BLE thread, within the check's 5 s timeout.
constexpr milliseconds bluetoothQueryTimeout{4500};
const char* const firmwareTitle = QT_TRANSLATE_NOOP("hwio::diag", "J-Link firmware");
// Plan 0041 (ADR-0341, ADR-0342): STICKER over NFC.
const char* const pcscTitle = QT_TRANSLATE_NOOP("hwio::diag", "Smart-card service (NFC)");
const char* const nfcAccessTitle = QT_TRANSLATE_NOOP("hwio::diag", "NFC reader access");
const char* const cryptoTitle = QT_TRANSLATE_NOOP("hwio::diag", "Encryption library");
const char* const dirsTitle = QT_TRANSLATE_NOOP("hwio::diag", "Settings and log folders");
// Plan 0068 E2 (ADR-0463, ADR-0464): the database of saved STICKERs.
const char* const stickerDbTitle = QT_TRANSLATE_NOOP("hwio::diag", "Saved STICKERs");
const char* const stickerKeysTitle = QT_TRANSLATE_NOOP("hwio::diag", "STICKER key protection");
// How often a STICKER check looks at the database's reply (and at its stop token).
constexpr milliseconds stickerPollInterval{20};

// State shared by the checks of one environmentChecks() list (one thread at a time).
struct SharedState {
    std::optional<jlink::LibraryLocation> location;
    std::unique_ptr<jlink::ProbeEnumerator> enumerator; // unloaded after probe-firmware
    std::vector<jlink::ProbeInfo> probes;
    // usb-access (plan 0047): the J-Link USB scan (Driver mode) and, on Linux, the access error
    // of a SEGGER device this account cannot open (it takes precedence in `probes`).
    std::optional<Result<std::vector<UsbProbeDevice>>> usbScan;
    std::optional<Error> usbAccessDenied;
    std::size_t pcscReaders = 0; // plan 0041: readers the smart-card service lists
    // Plan 0068 E2: `sticker-database` found no database file (nothing to protect yet), or one
    // that cannot be used (its warning says why; `sticker-key-protection` is Skipped).
    bool stickerDatabaseMissing = false;
    bool stickerDatabaseUnusable = false;
};

std::shared_ptr<IUsbProbeScanner> usbScannerOf(const EnvironmentContext& context) {
    if (context.usbScanner) {
        return context.usbScanner;
    }
#ifdef Q_OS_WIN
    return platformUsbProbeScanner();
#else
    return sysfsUsbProbeScanner(context.usbSysfsRoot);
#endif
}

std::string folderOf(const fs::path& library) {
    const fs::path parent = library.parent_path();
    return toUtf8(parent.empty() ? library : parent);
}

device::RegistryOptions registryOptions(const EnvironmentContext& context) {
    device::RegistryOptions options = device::RegistryOptions::defaults();
    if (!context.instanceRoot.empty()) {
        options.instanceRoot = context.instanceRoot;
    }
    if (!context.lockDirectory.empty()) {
        options.lockDirectory = context.lockDirectory;
    }
    return options;
}

// ---- jlink-software ----------------------------------------------------------------------------

CheckResult checkJLink(const Check& check, const EnvironmentContext& context, SharedState& state) {
    auto location = jlink::locateLibrary(context.jlink);
    if (!location) {
        return problemResult(check, CheckStatus::Failed, std::move(location).error());
    }
    const fs::path instanceRoot = context.instanceRoot.empty()
                                      ? jlink::JLinkLibrary::defaultInstanceRoot()
                                      : context.instanceRoot;
    // ADR-0030 / ADR-0093: an own library copy, kept for the `probes` check.
    auto enumerator = jlink::ProbeEnumerator::load(*location, instanceRoot);
    if (!enumerator) {
        return problemResult(check, CheckStatus::Failed, std::move(enumerator).error());
    }
    const std::uint32_t version = enumerator->libraryVersion();
    state.location = *location;
    state.enumerator = std::make_unique<jlink::ProbeEnumerator>(std::move(*enumerator));
    if (context.facts) {
        context.facts->jlinkLibrary = location->path;
        context.facts->jlinkVersion = version;
    }
    return okResult(check, std::format("{} · {}", jlink::formatLibraryVersion(version),
                                       folderOf(location->path)));
}

// ---- jlink-presence (plan 0078, ADR-0508) -------------------------------------------------------

CheckResult checkPresence(const Check& check, const EnvironmentContext& context) {
    const JLinkPresence presence = detectJLink(context);
    if (context.facts) {
        context.facts->jlinkPresence = presence;
    }
    const auto devices = static_cast<qsizetype>(presence.usbDevices);
    const QString text =
        presence.softwareFound
            ? QCoreApplication::translate(
                  "hwio::diag", "J-Link Software: found · SEGGER USB devices: %1", "jlink-presence")
                  .arg(devices)
            : QCoreApplication::translate("hwio::diag",
                                          "J-Link Software: not found · SEGGER USB devices: %1",
                                          "jlink-presence")
                  .arg(devices);
    return okResult(check, text.toStdString());
}

// ---- nrfutil -----------------------------------------------------------------------------------

CheckResult checkNrfUtil(const Check& check, const EnvironmentContext& context) {
    const auto warning = [&check](Error error) {
        std::string text =
            QCoreApplication::translate("hwio::diag", "%1 — needed only for LTE modem firmware")
                .arg(QString::fromStdString(error.message))
                .toStdString();
        return problemResult(check, CheckStatus::Warning, std::move(error), std::move(text));
    };
    auto executable = nrfutil::locate(context.nrfutil);
    if (!executable) {
        Error error = std::move(executable).error();
        CheckResult result = warning(error);
        result.result = QCoreApplication::translate(
                            "hwio::diag", "Not found — needed only for LTE modem firmware")
                            .toStdString();
        return result;
    }
    auto info = nrfutil::checkVersions(*executable, std::chrono::seconds(4));
    if (!info) {
        return warning(std::move(info).error());
    }
    if (context.facts) {
        context.facts->nrfUtil = info->executable;
        context.facts->nrfUtilVersion = nrfutil::formatVersion(info->core);
        context.facts->nrfUtilDeviceVersion = nrfutil::formatVersion(info->device);
    }
    return okResult(check, QCoreApplication::translate("hwio::diag", "%1, device %2")
                               .arg(toQString(nrfutil::formatVersion(info->core)),
                                    toQString(nrfutil::formatVersion(info->device)))
                               .toStdString());
}

// ---- usb-access --------------------------------------------------------------------------------

CheckResult checkUsbDriver(const Check& check, const EnvironmentContext& context,
                           SharedState& state) {
    state.usbScan = usbScannerOf(context)->scan();
    const auto& scan = *state.usbScan;
    if (!scan) {
        qCInfo(log::lcDiag).noquote()
            << "J-Link USB driver not checked:" << toQString(scan.error().detail);
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag", "Could not be checked").toStdString());
    }
    if (scan->empty()) {
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag", "No J-Link connected").toStdString());
    }
    const bool anyWorking = std::ranges::any_of(*scan, [](const UsbProbeDevice& device) {
        return device.driver == UsbProbeDevice::Driver::Working;
    });
    const bool anyBroken = std::ranges::any_of(*scan, [](const UsbProbeDevice& device) {
        return device.driver == UsbProbeDevice::Driver::Missing ||
               device.driver == UsbProbeDevice::Driver::Problem;
    });
    if (!anyWorking && anyBroken) {
        return problemResult(
            check, CheckStatus::Failed, driverMissingError(*scan),
            QCoreApplication::translate("hwio::diag", "Driver missing").toStdString());
    }
    return okResult(check, QCoreApplication::translate("hwio::diag", "Driver ready").toStdString());
}

CheckResult checkUsbAccessRights(const Check& check, const EnvironmentContext& context,
                                 SharedState& state) {
    auto devices = checkUsbAccess(context.usbSysfsRoot, context.usbDevRoot);
    if (!devices) {
        qCInfo(log::lcDiag).noquote()
            << "USB access not checked:" << toQString(devices.error().detail);
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag", "Could not be checked").toStdString());
    }
    if (devices->empty()) {
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag", "No J-Link connected").toStdString());
    }
    if (auto denied = usbAccessDeniedError(*devices)) {
        state.usbAccessDenied = *denied;
        return problemResult(check, CheckStatus::Failed, std::move(*denied));
    }
    // Review R1: e.g. SEGGER's own 99-jlink.rules (MODE="0666") keeps the probe world-rw.
    if (auto world = usbWorldAccessibleError(*devices)) {
        return problemResult(
            check, CheckStatus::Warning, std::move(*world),
            QCoreApplication::translate("hwio::diag", "Accessible to every account").toStdString());
    }
    return okResult(check,
                    QCoreApplication::translate("hwio::diag", "Access granted").toStdString());
}

CheckResult checkUsb(const Check& check, const EnvironmentContext& context, SharedState& state) {
    switch (context.usbCheckMode) {
    case UsbCheckMode::Access:
        return checkUsbAccessRights(check, context, state);
    case UsbCheckMode::Driver:
        return checkUsbDriver(check, context, state);
    case UsbCheckMode::None:
        break;
    }
    return skippedResult(
        check,
        QCoreApplication::translate("hwio::diag", "Not needed on this system").toStdString());
}

// Why the library lists no probe (plan 0047, ADR-0441): the Linux access error first (as
// libs/device's explainProbeError), then the USB scan of usb-access (or an own one when absent).
Error noProbeFound(const EnvironmentContext& context, SharedState& state) {
    if (state.usbAccessDenied) {
        return *state.usbAccessDenied;
    }
    if (context.usbCheckMode == UsbCheckMode::None) {
        return makeError(ErrorCode::ProbeNotFound);
    }
    if (!state.usbScan) {
        state.usbScan = usbScannerOf(context)->scan();
    }
    return noProbeError(*state.usbScan);
}

// ---- probe-holders -----------------------------------------------------------------------------

CheckResult checkHolders(const Check& check, const EnvironmentContext& context,
                         const std::stop_token& stop) {
    const std::shared_ptr<IProcessSource> source =
        context.processes ? context.processes : platformProcessSource();
    auto holders = findProbeHolders(*source, stop);
    if (!holders) {
        if (holders.error().code == ErrorCode::IoReadFailed) {
            return skippedResult(
                check,
                QCoreApplication::translate("hwio::diag", "Could not be checked").toStdString());
        }
        Error error = makeError(ErrorCode::DiagCheckTimeout, holders.error().detail);
        setText(error, ErrorText::Message, "hwio::diag",
                QT_TRANSLATE_NOOP("hwio::diag", "The check \"%1\" did not finish in time."),
                {localizedText("hwio::diag", check.titleSourceText)});
        return problemResult(check, CheckStatus::Warning, std::move(error),
                             QCoreApplication::translate("hwio::diag", "Incomplete").toStdString());
    }
    if (holders->empty()) {
        return okResult(check,
                        QCoreApplication::translate("hwio::diag", "None found").toStdString());
    }
    QStringList running;
    std::string detail;
    for (const ProcessMatch& holder : *holders) {
        running.push_back(QCoreApplication::translate("hwio::diag", "%1 (PID %2) is running")
                              .arg(QString::fromStdString(holder.displayName))
                              .arg(holder.pid));
        detail +=
            std::format("{}{} pid {}", detail.empty() ? "" : "; ", holder.executable, holder.pid);
    }
    const ProcessMatch& first = holders->front();
    Error error = makeError(ErrorCode::ProbeHeldByProgram, detail);
    setText(error, ErrorText::Message, "hwio::diag",
            QT_TRANSLATE_NOOP("hwio::diag", "%1 (PID %2) is running and may be using the J-Link."),
            {QString::fromStdString(first.displayName), first.pid});
    setText(error, ErrorText::Suggestion, "hwio::diag",
            QT_TRANSLATE_NOOP("hwio::diag", "Close %1 and try again."),
            {QString::fromStdString(first.displayName)});
    return problemResult(check, CheckStatus::Warning, std::move(error),
                         running.join(QStringLiteral("; ")).toStdString());
}

// ---- probes ------------------------------------------------------------------------------------

std::string ownerText(const device::ProbeLockOwner& owner) {
    return owner.pid > 0 ? std::format("{} (PID {})", owner.app, owner.pid) : owner.app;
}

CheckResult checkProbes(const Check& check, const EnvironmentContext& context, SharedState& state) {
    if (!state.enumerator) {
        return skippedResult(check, QCoreApplication::translate(
                                        "hwio::diag", "Skipped: an earlier check did not pass")
                                        .toStdString());
    }
    auto probes = state.enumerator->enumerate();
    if (!probes) {
        return problemResult(check, CheckStatus::Warning, std::move(probes).error());
    }
    state.probes = *probes;
    if (probes->empty()) {
        return problemResult(check, CheckStatus::Warning, noProbeFound(context, state),
                             QCoreApplication::translate("hwio::diag", "None found").toStdString());
    }
    const device::RegistryOptions options = registryOptions(context);
    QStringList serials;
    for (const jlink::ProbeInfo& probe : *probes) {
        serials.push_back(QString::number(probe.serialNumber));
        if (context.facts) {
            EnvironmentFacts::Probe fact{.info = probe, .inUseBy = {}, .firmware = std::nullopt};
            if (const auto owner =
                    device::ProbeLock::owner(probe.serialNumber, options.lockDirectory)) {
                fact.inUseBy = ownerText(*owner);
            }
            context.facts->probes.push_back(std::move(fact));
        }
    }
    return okResult(check, QCoreApplication::translate("hwio::diag", "%1 found: %2")
                               .arg(probes->size())
                               .arg(serials.join(QStringLiteral(", ")))
                               .toStdString());
}

// ---- probe-firmware ----------------------------------------------------------------------------

// The firmware of a probe in the report facts (`firmware`: the probe's firmware string, when
// known).
void recordFirmware(const EnvironmentContext& context, std::uint32_t serial,
                    jlink::FirmwareStatus status, std::optional<std::string_view> firmware) {
    if (!context.facts) {
        return;
    }
    for (EnvironmentFacts::Probe& fact : context.facts->probes) {
        if (fact.info.serialNumber == serial) {
            if (firmware) {
                fact.info.firmware = std::string(*firmware);
            }
            fact.firmware = status;
        }
    }
}

// probe.firmware_outdated for an outdated or newer probe firmware.
Error outdatedError(jlink::FirmwareStatus status, std::string detail) {
    Error error = makeError(ErrorCode::ProbeFirmwareOutdated, std::move(detail));
    if (status == jlink::FirmwareStatus::Newer) {
        setText(error, ErrorText::Message, "hwio::device",
                QT_TRANSLATE_NOOP("hwio::device",
                                  "The J-Link firmware is newer than the J-Link library."));
    }
    return error;
}

// Plan 0060 B5 (ADR-0428), plan 0069 F5: the status and firmware string a session of this
// process read when it opened a probe whose lock this process holds (the GUI's own console);
// nullopt for another process's lock, a session that has not read it, or without a lookup (the
// CLI).
std::optional<OwnProbeFirmware> ownSessionFirmware(const EnvironmentContext& context,
                                                   const device::ProbeLockOwner& owner,
                                                   std::uint32_t serial) {
    if (!context.ownSessionFirmware || owner.pid != QCoreApplication::applicationPid()) {
        return std::nullopt;
    }
    return context.ownSessionFirmware(serial);
}

// What checkFirmware() found over the probes.
struct FirmwareTally {
    std::optional<Error> outdated;
    std::optional<Error> notInspected; // the first probe that could not be opened (review V8)
    int checked = 0;
    int unknown = 0;
    int inUse = 0;

    // A probe whose status is known; `detail` makes the outdated error's detail.
    void judge(jlink::FirmwareStatus status, const std::function<std::string()>& detail) {
        ++checked;
        if (status == jlink::FirmwareStatus::Unknown) {
            ++unknown; // not a failure: nothing is known to be wrong (review R11, HIL 2026-10-16)
        } else if (status != jlink::FirmwareStatus::Current && !outdated) {
            outdated = outdatedError(status, detail());
        }
    }

    [[nodiscard]] CheckResult result(const Check& check) {
        if (outdated) {
            return problemResult(check, CheckStatus::Warning, std::move(*outdated));
        }
        if (notInspected) {
            // Not "in use": nothing holds the probe, it could not be opened (e.g. USB access, a
            // program outside HARDWARIO Monitor, a failing probe). The error says why.
            const QString text =
                QCoreApplication::translate("hwio::diag", "Could not be checked: %1")
                    .arg(toQString(notInspected->message));
            return problemResult(check, CheckStatus::Warning, std::move(*notInspected),
                                 text.toStdString());
        }
        if (checked == 0) {
            return skippedResult(check, QCoreApplication::translate(
                                            "hwio::diag", "Not checked: the J-Link is in use")
                                            .toStdString());
        }
        if (unknown > 0) {
            // Plan 0060 B4 (ADR-0428): not a problem, but not a pass either: neutral (Skipped).
            return skippedResult(
                check,
                QCoreApplication::translate("hwio::diag", "Could not be verified").toStdString());
        }
        if (inUse > 0) {
            return okResult(check, QCoreApplication::translate(
                                       "hwio::diag", "Current (a J-Link in use was not checked)")
                                       .toStdString());
        }
        return okResult(check, QCoreApplication::translate("hwio::diag", "Current").toStdString());
    }
};

CheckResult checkFirmware(const Check& check, const EnvironmentContext& context, SharedState& state,
                          const std::stop_token& stop) {
    state.enumerator.reset(); // the probes are listed: unload that copy (ADR-0030)
    if (!state.location) {
        return skippedResult(check, QCoreApplication::translate(
                                        "hwio::diag", "Skipped: an earlier check did not pass")
                                        .toStdString());
    }
    std::vector<jlink::ProbeInfo> usbProbes;
    for (const jlink::ProbeInfo& probe : state.probes) {
        if (probe.connection == jlink::Connection::Usb) {
            usbProbes.push_back(probe);
        }
    }
    if (usbProbes.empty()) {
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag", "No J-Link connected").toStdString());
    }
    const device::RegistryOptions options = registryOptions(context);
    const device::SessionRegistry registry(options);
    FirmwareTally tally;
    for (const jlink::ProbeInfo& probe : usbProbes) {
        if (stop.stop_requested()) {
            break;
        }
        if (const auto owner =
                device::ProbeLock::owner(probe.serialNumber, options.lockDirectory)) {
            const auto own = ownSessionFirmware(context, *owner, probe.serialNumber);
            if (!own) {
                ++tally.inUse; // a session holds it: not opened here (ADR-0058)
                continue;
            }
            const jlink::FirmwareStatus status = own->status;
            recordFirmware(context, probe.serialNumber, status,
                           own->firmware.empty() ? std::nullopt
                                                 : std::optional<std::string_view>(own->firmware));
            tally.judge(status, [&] {
                return std::format("J-Link {} firmware: {} (read by this application's session)",
                                   probe.serialNumber, jlink::firmwareStatusId(status));
            });
            continue;
        }
        auto details = device::inspectProbe(registry, *state.location, probe.serialNumber);
        if (!details) {
            Error error = std::move(details).error();
            qCInfo(log::lcDiag).noquote() << "Probe" << probe.serialNumber
                                          << "firmware not checked:" << toQString(error.detail);
            if (error.code == ErrorCode::ProbeInUseByOtherProcess) {
                ++tally.inUse; // locked by a session since the owner() check above
            } else if (!tally.notInspected) {
                error.detail = std::format("J-Link {}: {}", probe.serialNumber, error.detail);
                tally.notInspected = std::move(error);
            }
            continue;
        }
        const device::ProbeDetails& inspected = *details;
        recordFirmware(context, probe.serialNumber, inspected.firmwareStatus,
                       inspected.probe.firmware);
        tally.judge(inspected.firmwareStatus, [&] {
            return std::format("J-Link {} firmware: {}; library: {}", probe.serialNumber,
                               inspected.probe.firmware, inspected.libraryFirmware);
        });
    }
    return tally.result(check);
}

// ---- app-dirs ----------------------------------------------------------------------------------

std::optional<Error> checkWritable(const fs::path& directory) {
    if (directory.empty()) {
        return std::nullopt;
    }
    std::error_code error;
    fs::create_directories(directory, error);
    if (error) {
        return makeError(ErrorCode::IoWriteFailed,
                         std::format("{}: {}", toUtf8(directory), error.message()));
    }
    QTemporaryFile probe(QString::fromStdU16String(directory.u16string()) +
                         QStringLiteral("/.hwio-write-check-XXXXXX"));
    if (!probe.open() || probe.write("x", 1) != 1) {
        return makeError(ErrorCode::IoWriteFailed, std::format("{}: {}", toUtf8(directory),
                                                               probe.errorString().toStdString()));
    }
    return std::nullopt;
}

CheckResult checkDirs(const Check& check, const EnvironmentContext& context) {
    for (const fs::path& directory : {context.settingsDir, context.logDir}) {
        if (auto error = checkWritable(directory)) {
            return problemResult(check, CheckStatus::Failed, std::move(*error));
        }
    }
    return okResult(check, QCoreApplication::translate("hwio::diag", "Writable").toStdString());
}

// ---- bluetooth (M5, ADR-0088)
// ---------------------------------------------------------------------

// Plan 0041: the PC/SC library loads and the service answers. Never Failed: NFC is optional.
CheckResult checkPcsc(const Check& check, SharedState& state) {
    auto api = device::createPcscApi();
    if (!api) {
        return problemResult(check, CheckStatus::Warning, std::move(api).error());
    }
    auto readers = hw::pcsc::enumerateReaders(**api);
    if (!readers) {
        return problemResult(check, CheckStatus::Warning, std::move(readers).error());
    }
    state.pcscReaders = readers->size();
    if (readers->empty()) {
        return okResult(check,
                        QCoreApplication::translate("hwio::diag", "Running, no reader connected")
                            .toStdString());
    }
    QStringList names;
    for (const hw::pcsc::ReaderInfo& reader : *readers) {
        names.append(toQString(reader.name));
    }
    // The count in a variable: Qt 6.8 lupdate skips a translate() whose %n argument is a cast.
    const int count = static_cast<int>(readers->size());
    return okResult(check, QCoreApplication::translate("hwio::diag", "%n reader(s): %1", "", count)
                               .arg(names.join(QStringLiteral(", ")))
                               .toStdString());
}

// Plan 0041 (Linux): USB CCID readers (interface class 0x0B in sysfs) that PC/SC does not list
// usually lack access rights for pcscd (LIBUSB_ERROR_ACCESS, seen 2026-11-06): re-plug after
// installing libccid.
CheckResult checkNfcAccess(const Check& check, const EnvironmentContext& context,
                           const SharedState& state) {
#ifdef __linux__
    std::size_t ccid = 0;
    std::error_code ec;
    const fs::path devices = context.usbSysfsRoot / "bus/usb/devices";
    for (const auto& entry : fs::directory_iterator(devices, ec)) {
        QFile file(QString::fromStdU16String((entry.path() / "bInterfaceClass").u16string()));
        if (file.open(QIODevice::ReadOnly) && file.read(8).trimmed() == "0b") {
            ++ccid;
        }
        if (ccid > 64) {
            break; // bound
        }
    }
    if (ccid == 0) {
        return okResult(check,
                        QCoreApplication::translate("hwio::diag", "No USB smart-card reader found")
                            .toStdString());
    }
    if (state.pcscReaders == 0) {
        Error error = makeError(ErrorCode::NfcNoReader,
                                std::format("{} USB CCID interface(s), 0 PC/SC readers", ccid));
        setText(error, ErrorText::Cause, "hwio::diag",
                QT_TRANSLATE_NOOP("hwio::diag",
                                  "A USB smart-card reader is connected, but the smart-card "
                                  "service does not see it (usually missing access rights or a "
                                  "missing libccid)."));
        setText(error, ErrorText::Suggestion, "hwio::diag",
                QT_TRANSLATE_NOOP(
                    "hwio::diag",
                    "Install pcscd and libccid, then unplug the reader and plug it in again."));
        return problemResult(check, CheckStatus::Warning, std::move(error));
    }
    return okResult(
        check,
        QCoreApplication::translate("hwio::diag", "The readers are accessible").toStdString());
#else
    (void)context;
    (void)state;
    return skippedResult(check,
                         QCoreApplication::translate("hwio::diag", "Linux only").toStdString());
#endif
}

CheckResult checkCrypto(const Check& check) {
    auto library = crypto::CryptoLibrary::instance();
    if (!library) {
        return problemResult(check, CheckStatus::Warning, std::move(library).error());
    }
    return okResult(check, QStringLiteral("OpenSSL %1 (%2)")
                               .arg(toQString((*library)->versionText()),
                                    QString::fromStdU16String((*library)->path().u16string()))
                               .toStdString());
}

CheckResult checkBluetooth(const Check& check, const EnvironmentContext& context) {
    std::shared_ptr<ble::BleHost> host = context.ble;
    if (!host) {
        host = std::make_shared<ble::BleHost>(); // short-lived: stopped when the check returns
    }
    auto adapter = host->queryAdapter(bluetoothQueryTimeout);
    if (!adapter) {
        Error error = adapter.error().code == ErrorCode::Timeout
                          ? makeError(ErrorCode::DiagCheckTimeout, adapter.error().detail)
                          : std::move(adapter).error();
        return problemResult(check, CheckStatus::Warning, std::move(error));
    }
    // ADR-0427: the report hides this address (also when the adapter is off); the check text
    // keeps it.
    if (context.facts && !adapter->address.empty()) {
        context.facts->bluetoothAdapterAddresses.assign(1, adapter->address);
    }
    if (adapter->state == ble::AdapterState::PermissionUndetermined) {
        return okResult(check, QCoreApplication::translate("hwio::diag",
                                                           "Permission will be asked on first use")
                                   .toStdString());
    }
    if (auto problem = ble::adapterError(*adapter)) {
        // Never Failed: Bluetooth is optional (ADR-0088).
        return problemResult(check, CheckStatus::Warning, std::move(*problem));
    }
    QString result = QCoreApplication::translate("hwio::diag", "Adapter ready");
    if (!adapter->name.empty() && !adapter->address.empty()) {
        result +=
            QStringLiteral(" (%1, %2)").arg(toQString(adapter->name), toQString(adapter->address));
    } else if (!adapter->name.empty() || !adapter->address.empty()) {
        result += QStringLiteral(" (%1)").arg(
            toQString(adapter->name.empty() ? adapter->address : adapter->name));
    }
    return okResult(check, result.toStdString());
}

// ---- sticker-database, sticker-key-protection (plan 0068 E2) ---------------------------------

// The host's reply, or nullopt when the check's token was stopped first (timeout or the run's
// stop request; the reply is dropped, the host finishes the request anyway).
template <class T>
std::optional<T> waitForReply(std::future<T> future, const std::stop_token& stop) {
    while (future.wait_for(stickerPollInterval) != std::future_status::ready) {
        if (stop.stop_requested()) {
            return std::nullopt;
        }
    }
    return stickerdb::takeResult(std::move(future));
}

CheckResult stickerTimeout(const Check& check) {
    return problemResult(
        check, CheckStatus::Warning,
        makeError(ErrorCode::DiagCheckTimeout, "the database of saved STICKERs did not answer"));
}

// A database that cannot be used is a Warning, never Failed: STICKER support is optional
// (as the NFC checks). Never creates a database (environment.h).
CheckResult checkStickerDatabase(const Check& check, const EnvironmentContext& context,
                                 SharedState& state, const std::stop_token& stop) {
    if (!context.stickers || context.stickers->directory().empty()) {
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag", "Not used in this program run")
                       .toStdString());
    }
    std::error_code ec;
    const fs::path file = stickerdb::StickerDatabase::databaseFile(context.stickers->directory());
    if (!fs::exists(file, ec)) {
        state.stickerDatabaseMissing = true;
        return okResult(
            check, QCoreApplication::translate("hwio::diag", "Not created yet (no STICKER saved)")
                       .toStdString());
    }
    auto reply = waitForReply(
        context.stickers->run<stickerdb::DatabaseInfo>(
            [](stickerdb::StickerDatabase& db) -> Result<stickerdb::DatabaseInfo> {
                if (Status writable = stickerdb::takeResult(db.checkWritable()); !writable) {
                    return std::unexpected(std::move(writable).error());
                }
                return stickerdb::takeResult(db.info());
            }),
        stop);
    if (!reply || !*reply) {
        state.stickerDatabaseUnusable = true;
    }
    if (!reply) {
        return stickerTimeout(check);
    }
    if (!*reply) {
        return problemResult(check, CheckStatus::Warning, std::move(*reply).error());
    }
    const stickerdb::DatabaseInfo& info = **reply;
    return okResult(check,
                    QCoreApplication::translate(
                        "hwio::diag", "Writable, schema %1. STICKERs saved: %2, with a key: %3")
                        .arg(info.schemaVersion)
                        .arg(static_cast<qulonglong>(info.stickers))
                        .arg(static_cast<qulonglong>(info.withKey))
                        .toStdString());
}

QString keyProtectionText(stickerdb::KeySource source) {
    switch (source) {
    case stickerdb::KeySource::Keychain:
        return QCoreApplication::translate("hwio::diag", "System keychain");
    case stickerdb::KeySource::File:
        return QCoreApplication::translate("hwio::diag",
                                           "Key file in Monitor's data folder — less protected");
    case stickerdb::KeySource::None:
        break;
    }
    return QCoreApplication::translate("hwio::diag", "No key saved yet");
}

// D12 (ADR-0467): the reminder to export the keys is part of the result text, not a warning (no
// error id of its own; Settings → STICKER shows the same reminder).
QString withExportReminder(QString text, const stickerdb::DatabaseInfo& info) {
    if (!stickerdb::exportReminderDue(info)) {
        return text;
    }
    if (!info.lastExportWithKeys) {
        return QCoreApplication::translate(
                   "hwio::diag",
                   "%1. The keys were never exported: export the saved STICKERs with keys "
                   "(Saved STICKERs → Export…) as a backup.")
            .arg(text);
    }
    return QCoreApplication::translate(
               "hwio::diag", "%1. Keys added or changed since the last export with keys: %2. "
                             "Export the saved STICKERs with keys as a backup.")
        .arg(text)
        .arg(static_cast<qulonglong>(info.keysChangedSinceExport));
}

// Where the master key is kept and whether it can be read now (a keychain prompt may show).
CheckResult checkStickerKeys(const Check& check, const EnvironmentContext& context,
                             const SharedState& state, const std::stop_token& stop) {
    if (!context.stickers || state.stickerDatabaseMissing) {
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag", "No database of saved STICKERs yet")
                       .toStdString());
    }
    if (state.stickerDatabaseUnusable) {
        return skippedResult(
            check, QCoreApplication::translate("hwio::diag",
                                               "The database of saved STICKERs cannot be used")
                       .toStdString());
    }
    auto reply = waitForReply(
        context.stickers->run<stickerdb::DatabaseInfo>(
            [](stickerdb::StickerDatabase& db) -> Result<stickerdb::DatabaseInfo> {
                auto info = stickerdb::takeResult(db.info());
                if (!info || info->keySource == stickerdb::KeySource::None ||
                    info->keyAccess == stickerdb::KeyAccess::Unlocked) {
                    return info;
                }
                if (Status unlocked = stickerdb::takeResult(db.unlockKeys()); !unlocked) {
                    return std::unexpected(std::move(unlocked).error());
                }
                return stickerdb::takeResult(db.info());
            }),
        stop);
    if (!reply) {
        return stickerTimeout(check);
    }
    if (!*reply) {
        return problemResult(check, CheckStatus::Warning, std::move(*reply).error());
    }
    const stickerdb::DatabaseInfo& info = **reply;
    return okResult(check,
                    withExportReminder(keyProtectionText(info.keySource), info).toStdString());
}

} // namespace

QJsonObject toJson(const EnvironmentFacts& facts) {
    QJsonObject tools;
    if (facts.jlinkLibrary) {
        QJsonObject jlink;
        jlink.insert(QStringLiteral("path"), toQString(toUtf8(*facts.jlinkLibrary)));
        jlink.insert(QStringLiteral("version"),
                     toQString(jlink::formatLibraryVersion(facts.jlinkVersion)));
        tools.insert(QStringLiteral("jlink"), jlink);
    }
    if (facts.nrfUtil) {
        QJsonObject nrfUtil;
        nrfUtil.insert(QStringLiteral("path"), toQString(toUtf8(*facts.nrfUtil)));
        nrfUtil.insert(QStringLiteral("version"), toQString(facts.nrfUtilVersion));
        nrfUtil.insert(QStringLiteral("deviceVersion"), toQString(facts.nrfUtilDeviceVersion));
        tools.insert(QStringLiteral("nrfutil"), nrfUtil);
    }
    QJsonArray probes;
    for (const EnvironmentFacts::Probe& probe : facts.probes) {
        QJsonObject json;
        json.insert(QStringLiteral("serialNumber"), static_cast<qint64>(probe.info.serialNumber));
        json.insert(QStringLiteral("product"), toQString(probe.info.product));
        json.insert(QStringLiteral("connection"), probe.info.connection == jlink::Connection::Usb
                                                      ? QStringLiteral("usb")
                                                      : QStringLiteral("ip"));
        json.insert(QStringLiteral("firmware"), toQString(probe.info.firmware));
        json.insert(QStringLiteral("firmwareStatus"),
                    probe.firmware ? toQString(jlink::firmwareStatusId(*probe.firmware))
                                   : QStringLiteral("not checked"));
        json.insert(QStringLiteral("inUseBy"), toQString(probe.inUseBy));
        probes.append(json);
    }
    tools.insert(QStringLiteral("probes"), probes);
    return tools;
}

EnvironmentContext defaultEnvironment(std::optional<fs::path> jlinkOption,
                                      std::optional<fs::path> nrfUtilOption) {
    EnvironmentContext context;
    auto settings = Settings::openDefault();
    const Settings* settingsPtr = settings ? &*settings : nullptr;
    context.jlink = jlink::defaultLocatorOptions(std::move(jlinkOption), settingsPtr);
    context.nrfutil = nrfutil::defaultLocatorOptions(std::move(nrfUtilOption), settingsPtr);
    context.settingsDir = Settings::defaultFilePath().parent_path();
    context.logDir = log::defaultLogDirectory();
    return context;
}

JLinkPresence detectJLink(const EnvironmentContext& context) {
    JLinkPresence presence;
    // File system only: an override that is set but missing is not found (D2).
    presence.softwareFound = jlink::locateLibrary(context.jlink).has_value();
    const std::shared_ptr<IUsbProbeScanner> scanner = usbScannerOf(context);
    if (auto devices = scanner->scan()) {
        presence.usbDevices = std::min(devices->size(), maxUsbProbeDevices);
    } else {
        // macOS has no scan (ADR-0370); cfgmgr32 / sysfs errors: counted as no device.
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) {
            qCDebug(log::lcDiag).noquote()
                << "J-Link detection: USB scan failed, counted as no device:"
                << QString::fromStdString(devices.error().detail);
        }
    }
    return presence;
}

std::vector<std::string> environmentCheckIds() {
    return {
        "jlink-software",    "jlink-presence",
        "nrfutil",           "usb-access",
        "probe-holders",     "probes",
        "probe-firmware",    "app-dirs",
        "bluetooth",         "pcsc-service",
        "nfc-reader-access", "crypto-library",
        "sticker-database",  "sticker-key-protection",
    };
}

std::vector<Check> environmentChecks(const EnvironmentContext& context) {
    // The checks share the state and a copy of the context; std::function needs copyable lambdas.
    auto state = std::make_shared<SharedState>();
    auto ctx = std::make_shared<const EnvironmentContext>(context);
    std::vector<Check> checks;
    checks.push_back(Check{.id = "jlink-software",
                           .titleSourceText = jlinkTitle,
                           .timeout = milliseconds(5000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx, state](const std::stop_token&) {
        return checkJLink(check, *ctx, *state);
    };
    // Plan 0078 (ADR-0508): information only, never loads the library, no dependency.
    checks.push_back(Check{.id = "jlink-presence",
                           .titleSourceText = presenceTitle,
                           .timeout = milliseconds(5000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx](const std::stop_token&) {
        return checkPresence(check, *ctx);
    };
    checks.push_back(Check{.id = "nrfutil",
                           .titleSourceText = nrfUtilTitle,
                           .timeout = milliseconds(10000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx](const std::stop_token&) {
        return checkNrfUtil(check, *ctx);
    };
    checks.push_back(Check{
        .id = "usb-access",
        .titleSourceText = context.usbCheckMode == UsbCheckMode::Driver ? usbDriverTitle : usbTitle,
        .timeout = milliseconds(2000),
        .dependsOn = {},
        .run = {}});
    checks.back().run = [check = checks.back(), ctx, state](const std::stop_token&) {
        return checkUsb(check, *ctx, *state);
    };
    checks.push_back(Check{.id = "probe-holders",
                           .titleSourceText = holdersTitle,
                           .timeout = processScanTimeout,
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx](const std::stop_token& stop) {
        return checkHolders(check, *ctx, stop);
    };
    checks.push_back(Check{.id = "probes",
                           .titleSourceText = probesTitle,
                           .timeout = milliseconds(5000),
                           .dependsOn = {"jlink-software"},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx, state](const std::stop_token&) {
        return checkProbes(check, *ctx, *state);
    };
    // `probes` lists the probes it inspects (shared state), so it depends on it too (review V3).
    checks.push_back(Check{.id = "probe-firmware",
                           .titleSourceText = firmwareTitle,
                           .timeout = milliseconds(5000),
                           .dependsOn = {"jlink-software", "probes"},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx, state](const std::stop_token& stop) {
        return checkFirmware(check, *ctx, *state, stop);
    };
    checks.push_back(Check{.id = "app-dirs",
                           .titleSourceText = dirsTitle,
                           .timeout = milliseconds(5000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx](const std::stop_token&) {
        return checkDirs(check, *ctx);
    };
    checks.push_back(Check{.id = "bluetooth",
                           .titleSourceText = bluetoothTitle,
                           .timeout = milliseconds(5000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx](const std::stop_token&) {
        return checkBluetooth(check, *ctx);
    };
    // Plan 0041 (ADR-0341, ADR-0342): STICKER over NFC.
    checks.push_back(Check{.id = "pcsc-service",
                           .titleSourceText = pcscTitle,
                           .timeout = milliseconds(5000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), state](const std::stop_token&) {
        return checkPcsc(check, *state);
    };
    checks.push_back(Check{.id = "nfc-reader-access",
                           .titleSourceText = nfcAccessTitle,
                           .timeout = milliseconds(2000),
                           .dependsOn = {"pcsc-service"},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx, state](const std::stop_token&) {
        return checkNfcAccess(check, *ctx, *state);
    };
    checks.push_back(Check{.id = "crypto-library",
                           .titleSourceText = cryptoTitle,
                           .timeout = milliseconds(2000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back()](const std::stop_token&) {
        return checkCrypto(check);
    };
    // Plan 0068 E2 (ADR-0463, ADR-0464, ADR-0467): the database of saved STICKERs.
    checks.push_back(Check{.id = "sticker-database",
                           .titleSourceText = stickerDbTitle,
                           .timeout = milliseconds(10000),
                           .dependsOn = {},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx, state](const std::stop_token& stop) {
        return checkStickerDatabase(check, *ctx, *state, stop);
    };
    // The keychain may show a system prompt: the longest timeout a check may have.
    checks.push_back(Check{.id = "sticker-key-protection",
                           .titleSourceText = stickerKeysTitle,
                           .timeout = maxCheckTimeout,
                           .dependsOn = {"sticker-database"},
                           .run = {}});
    checks.back().run = [check = checks.back(), ctx, state](const std::stop_token& stop) {
        return checkStickerKeys(check, *ctx, *state, stop);
    };
    return checks;
}

} // namespace hwio::diag
