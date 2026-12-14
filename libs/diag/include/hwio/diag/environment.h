#pragma once

// The environment checks shared by `hwio doctor` and the wizards (plan/features/0007 § Check list
// texts, ADR-0068), in this order:
//   jlink-software  J-Link Software located, loadable, version >= 8.00         Failed when not
//   jlink-presence  J-Link Software found on disk (never loaded) and the       always Ok
//                   number of SEGGER USB devices (plan 0078, ADR-0508)         (information)
//   nrfutil         nRF Util and its device command (only for the LTE modem)   Warning when not
//   usb-access      Linux: USB access to SEGGER devices (ADR-0072)             Failed / Skipped
//                   Windows: J-Link USB driver (plan 0047, ADR-0370)           Failed / Skipped
//   probe-holders   programs that may hold the probe (ADR-0073)                Warning
//   probes          J-Link probes                                              Warning when none
//   probe-firmware  firmware of the free probes and of this process's own     Warning when
//                   (plan 0060 B5); Skipped "Could not be verified" if Unknown outdated
//   app-dirs        settings and log folders writable                          Failed when not
//   bluetooth       the Bluetooth adapter (ADR-0088)                           Warning
//   pcsc-service    the smart-card service and its readers (plan 0041)         Warning
//   nfc-reader-access  Linux: USB smart-card readers the service sees          Warning
//   crypto-library  OpenSSL 3 libcrypto (plan 0041, ADR-0342)                  Warning
//   sticker-database      the database of saved STICKERs opens, its schema,   Warning when not;
//                         writable (plan 0068 E2, ADR-0463)                    never created
//   sticker-key-protection  where the master key is kept (keychain / key file Warning when the
//                         "less protected"), reachable; the D12 export        keys cannot be
//                         reminder in the result text (ADR-0464, ADR-0467)    unlocked
// `probes` and `probe-firmware` need `jlink-software` (Skipped otherwise). The library copy loaded
// by `jlink-software` (ADR-0030, own instance directory) is kept for `probes` and unloaded after
// `probe-firmware` (or when the checks are destroyed).
//
// The checks run on one caller-owned thread (CheckRunner); they use no Qt objects across threads.
// `bluetooth` asks the BLE thread of EnvironmentContext::ble (or of a short-lived BleHost) for the
// adapter state (IBleApi::adapter(): it never scans, so no macOS permission prompt) and waits for
// the reply; it never touches QtBluetooth itself (plan 0011 E1).
//
// The two STICKER database checks use the process's own StickerDatabaseHost
// (EnvironmentContext::stickers; one database per process, ADR-0463) and wait for its replies with
// the check's timeout. They never create a database: when its file does not exist yet they report
// "Not created yet" without opening it. Their results contain counts and the kind of protection
// only - never a key, serial number, name or tag (the results go into the diagnostic report).

#include "hwio/core/usb_probe_scanner.h"
#include "hwio/diag/check.h"
#include "hwio/diag/process_scan.h"
#include "hwio/hw/ble/ble_host.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/jlink/types.h"
#include "hwio/hw/nrfutil/nrfutil.h"
#include "hwio/stickerdb/sticker_database_host.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QtSystemDetection>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hwio::diag {

// Plan 0078 (ADR-0508): what `jlink-presence` found. The lookup is the file system only
// (jlink::locateLibrary, the library is never loaded); a set override that does not exist counts
// as not found. usbDevices is at most maxUsbProbeDevices; a failing USB scan (macOS: no scan,
// ADR-0370; a cfgmgr32 error) counts as 0.
struct JLinkPresence {
    bool softwareFound = false;
    std::size_t usbDevices = 0;
    friend bool operator==(const JLinkPresence&, const JLinkPresence&) = default;
};

// What the checks found, for the diagnostic report (filled while they run).
struct EnvironmentFacts {
    std::optional<std::filesystem::path> jlinkLibrary;
    std::uint32_t jlinkVersion = 0;
    std::optional<std::filesystem::path> nrfUtil;
    std::string nrfUtilVersion;       // "7.13.0" ("" unknown)
    std::string nrfUtilDeviceVersion; // "2.7.4"
    struct Probe {
        jlink::ProbeInfo info;
        std::string inUseBy; // "hwio-monitor (PID 4242)", "" when free
        std::optional<jlink::FirmwareStatus> firmware;
    };
    std::vector<Probe> probes; // bounded by the library's probe list
    // Plan 0060 A5 (ADR-0427): the address of this computer's Bluetooth adapter as the
    // `bluetooth` check read it (at most one: the check queries the default adapter; empty when
    // unknown, e.g. macOS). Only for the report's redaction, not part of toJson().
    std::vector<std::string> bluetoothAdapterAddresses;
    // Plan 0078: the result of `jlink-presence` (nullopt when it did not run), for the GUI's
    // J-Link auto-detect; not part of toJson().
    std::optional<JLinkPresence> jlinkPresence;
};

[[nodiscard]] QJsonObject toJson(const EnvironmentFacts& facts);

// Plan 0060 B5, plan 0069 F5: what a session of this process read about its probe's firmware
// when it opened it (EnvironmentContext::ownSessionFirmware).
struct OwnProbeFirmware {
    jlink::FirmwareStatus status = jlink::FirmwareStatus::Unknown;
    std::string firmware; // the probe's firmware string ("" when unknown)
};

// What `usb-access` checks (plan 0047): Linux access rights, the Windows J-Link driver, or
// nothing (macOS, ADR-0370). Data, so the Windows behaviour is testable on every platform.
enum class UsbCheckMode : std::uint8_t {
    Access, // Linux: sysfs + /dev access rights (ADR-0072)
    Driver, // Windows: SEGGER devices and their driver (cfgmgr32)
    None,   // macOS: no USB scan
};

#ifdef Q_OS_WIN
inline constexpr UsbCheckMode platformUsbCheckMode = UsbCheckMode::Driver;
#elifdef Q_OS_LINUX
inline constexpr UsbCheckMode platformUsbCheckMode = UsbCheckMode::Access;
#else
inline constexpr UsbCheckMode platformUsbCheckMode = UsbCheckMode::None;
#endif

struct EnvironmentContext {
    // Overrides as in M1/M2: CLI option > environment > setting > auto (defaultEnvironment()).
    jlink::LocatorOptions jlink;
    nrfutil::LocatorOptions nrfutil;
    std::filesystem::path settingsDir;
    std::filesystem::path logDir;
    std::shared_ptr<IProcessSource> processes; // nullptr = the platform source
    // Library copies and probe locks; empty = the defaults (JLinkLibrary::defaultInstanceRoot(),
    // ProbeLock::defaultDirectory()).
    std::filesystem::path instanceRoot;
    std::filesystem::path lockDirectory;
    std::filesystem::path usbSysfsRoot = "/sys"; // ADR-0072 (tests: a temporary tree)
    std::filesystem::path usbDevRoot = "/dev";
    UsbCheckMode usbCheckMode = platformUsbCheckMode;
    // The J-Link USB presence scan of `usb-access` (Driver mode) and of `probes` when the library
    // lists no probe (ADR-0441). nullptr = the platform scanner; on Linux and in tests the sysfs
    // scanner on usbSysfsRoot. Used on the checks' thread only.
    std::shared_ptr<IUsbProbeScanner> usbScanner;
    // Filled by the checks when set (diagnostic report).
    std::shared_ptr<EnvironmentFacts> facts;
    // M5 (ADR-0088): the application's BLE thread; nullptr = the `bluetooth` check creates a
    // short-lived host.
    std::shared_ptr<ble::BleHost> ble;
    // Plan 0060 B5 (ADR-0428), plan 0069 F5: the firmware status and string that a session of
    // this process read when it opened the probe with this serial number, nullopt when none did.
    // `probe-firmware` asks it for a probe whose lock this process holds, instead of reporting the
    // probe as in use. Called on the checks' thread, so it must not touch owner-thread objects
    // (the GUI passes a copy taken on its thread). Empty = not asked (the CLI: another process).
    std::function<std::optional<OwnProbeFirmware>(std::uint32_t)> ownSessionFirmware;
    // Plan 0068 E2: the database of saved STICKERs of this process (the GUI's
    // StickerDatabaseService, the CLI's StickerStore) for `sticker-database` and
    // `sticker-key-protection`; the host is thread-safe. nullptr: both checks are Skipped.
    std::shared_ptr<stickerdb::StickerDatabaseHost> stickers;
};

// The context of this user: the given CLI overrides, the environment, the settings, the default
// settings and log directories (requires initApplicationIdentity()).
[[nodiscard]] EnvironmentContext
defaultEnvironment(std::optional<std::filesystem::path> jlinkOption = std::nullopt,
                   std::optional<std::filesystem::path> nrfUtilOption = std::nullopt);

[[nodiscard]] std::vector<Check> environmentChecks(const EnvironmentContext& context);

// Plan 0078 (ADR-0508): the J-Link Software lookup (context.jlink, file system only) and the USB
// scan (context.usbScanner, else the platform / sysfs scanner) of `jlink-presence`. Never loads
// the J-Link library. Runs on the caller's thread (the scanner is not thread-safe).
[[nodiscard]] JLinkPresence detectJLink(const EnvironmentContext& context);

// The ids in execution order (UI check lists before the results arrive).
[[nodiscard]] std::vector<std::string> environmentCheckIds();

} // namespace hwio::diag
