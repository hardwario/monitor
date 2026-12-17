#include "hwio/device/probe_tools.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/probe_lock.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/jlink/clock.h"
#include "hwio/hw/jlink/jlink_library.h"
#include "hwio/hw/jlink/jlink_probe.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/jlink/types.h"
#include "no_probe.h"

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace hwio::device {

namespace {

// A library copy with one open, locked probe.
struct OpenProbe {
    std::unique_ptr<jlink::JLinkLibrary> library;
    std::unique_ptr<jlink::JLinkProbe> probe; // uses *library
    std::optional<ProbeLock> lock;
    jlink::ProbeInfo info;

    OpenProbe() = default;
    OpenProbe(const OpenProbe&) = delete;
    OpenProbe& operator=(const OpenProbe&) = delete;
    OpenProbe(OpenProbe&&) noexcept = default;
    OpenProbe& operator=(OpenProbe&&) noexcept = default;
    ~OpenProbe() {
        if (probe) {
            probe->close();
        }
        probe.reset(); // before the library it uses
    }
};

// The first listed probe that no session of this process uses and that is not locked; its lock.
// Plan 0047 (ADR-0441): with no probe listed, probe.not_found is refined by one USB scan.
Result<ProbeLock> lockFirstFree(const SessionRegistry& registry, jlink::JLinkProbe& probe) {
    auto probes = probe.list();
    if (!probes) {
        return std::unexpected(std::move(probes).error());
    }
    if (probes->empty()) {
        return std::unexpected(
            refineNoProbeError(registry.options(), makeError(ErrorCode::ProbeNotFound)));
    }
    std::optional<Error> lockError;
    for (const jlink::ProbeInfo& candidate : *probes) {
        if (registry.sessionForProbe(candidate.serialNumber) != nullptr) {
            continue;
        }
        auto lock = ProbeLock::acquire(candidate.serialNumber, registry.options().lockDirectory);
        if (lock) {
            return lock;
        }
        if (!lockError) {
            lockError = std::move(lock).error();
        }
    }
    if (lockError) {
        return std::unexpected(std::move(*lockError));
    }
    return fail(ErrorCode::ProbeNotFound);
}

// `registry` (nullable, non-owning) is used only without a serial number (lockFirstFree); the
// registry-free overloads always pass a serial number.
Result<OpenProbe> openExclusive(const RegistryOptions& options, const SessionRegistry* registry,
                                const jlink::LibraryLocation& location,
                                std::optional<std::uint32_t> serialNumber) {
    auto library = jlink::JLinkLibrary::loadCopy(location, options.instanceRoot);
    if (!library) {
        return std::unexpected(std::move(library).error());
    }
    OpenProbe open;
    open.library = std::move(*library);
    open.probe = std::make_unique<jlink::JLinkProbe>(*open.library, jlink::SystemClock::instance());
    Result<ProbeLock> lock = fail(ErrorCode::ProbeNotFound);
    if (serialNumber) {
        lock = ProbeLock::acquire(*serialNumber, options.lockDirectory);
    } else if (registry != nullptr) {
        lock = lockFirstFree(*registry, *open.probe);
    }
    if (!lock) {
        return std::unexpected(std::move(lock).error());
    }
    const std::uint32_t chosen = lock->serialNumber();
    open.lock = std::move(*lock);
    auto info = open.probe->open(chosen);
    if (!info) {
        // Plan 0047 Amendment 1: the order of the session worker (detail::explainProbeError()) — a
        // network J-Link's error unchanged (R2), then usb.access_denied (R1), then, open by serial
        // number with no probe listed at all, the USB scan (the list is read again only on this
        // failure path).
        jlink::JLinkProbe& probe = *open.probe;
        return std::unexpected(detail::explainProbeError(
            std::move(info).error(), probe.openRejectedNetworkProbe(),
            [&probe] {
                const auto probes = probe.list();
                return probes && probes->empty();
            },
            detail::usbRoots(options.usbSysfsRoot, options.usbDevRoot), options.usbScanner));
    }
    open.info = std::move(*info);
    return open;
}

// The probe must not be used by a session of this process.
Status checkRegistry(const SessionRegistry& registry, std::optional<std::uint32_t> serialNumber) {
    if (serialNumber) {
        if (auto available = registry.checkAvailable(serialNumber);
            !available && available.error().code == ErrorCode::ProbeOpenFailed) {
            return std::unexpected(std::move(available).error());
        }
    }
    return {};
}

Result<ProbeDetails> inspect(const RegistryOptions& options, const SessionRegistry* registry,
                             const jlink::LibraryLocation& location,
                             std::optional<std::uint32_t> serialNumber) {
    auto open = openExclusive(options, registry, location, serialNumber);
    if (!open) {
        return std::unexpected(std::move(open).error());
    }
    ProbeDetails details;
    details.libraryPath = location.path;
    details.libraryVersion = open->library->libraryVersion();
    details.probe = open->info;
    details.firmwareStatus = open->probe->firmwareStatus();
    if (auto embedded =
            open->library->embeddedFirmwareString(jlink::firmwareId(open->info.firmware))) {
        details.libraryFirmware = std::move(*embedded);
    }
    if (auto status = open->probe->hardwareStatus()) {
        details.targetMillivolts = status->targetMillivolts;
    }
    open->library->flushMessages();
    return details;
}

Result<FirmwareUpdate> update(const RegistryOptions& options, const SessionRegistry* registry,
                              const jlink::LibraryLocation& location,
                              std::optional<std::uint32_t> serialNumber) {
    // Opened normally: the status "before" comes from a Normal open (review R24); updateFirmware()
    // reopens in FirmwareUpdate mode only when needed, then normally to verify (R11).
    auto open = openExclusive(options, registry, location, serialNumber);
    if (!open) {
        return std::unexpected(std::move(open).error());
    }
    auto result = open->probe->updateFirmware();
    if (!result) {
        return std::unexpected(std::move(result).error());
    }
    return FirmwareUpdate{.serialNumber = open->info.serialNumber,
                          .before = result->before,
                          .verified = result->verified};
}

} // namespace

Result<ProbeDetails> inspectProbe(const SessionRegistry& registry,
                                  const jlink::LibraryLocation& location,
                                  std::optional<std::uint32_t> serialNumber) {
    if (auto available = checkRegistry(registry, serialNumber); !available) {
        return std::unexpected(std::move(available).error());
    }
    return inspect(registry.options(), &registry, location, serialNumber);
}

Result<ProbeDetails> inspectProbe(const RegistryOptions& options,
                                  const jlink::LibraryLocation& location,
                                  std::uint32_t serialNumber) {
    return inspect(options, nullptr, location, serialNumber);
}

Result<FirmwareUpdate> updateProbeFirmware(const SessionRegistry& registry,
                                           const jlink::LibraryLocation& location,
                                           std::optional<std::uint32_t> serialNumber) {
    if (auto available = checkRegistry(registry, serialNumber); !available) {
        return std::unexpected(std::move(available).error());
    }
    return update(registry.options(), &registry, location, serialNumber);
}

Result<FirmwareUpdate> updateProbeFirmware(const RegistryOptions& options,
                                           const jlink::LibraryLocation& location,
                                           std::uint32_t serialNumber) {
    return update(options, nullptr, location, serialNumber);
}

} // namespace hwio::device
