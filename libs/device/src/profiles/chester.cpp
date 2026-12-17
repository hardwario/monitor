// HARDWARIO CHESTER (plan/features/0002-m1-jlink-rtt.md, plan/features/0003-m2-flashing.md;
// py-hardwario hardwario/chester/cli/app.py, lte.py, hardwario/device/nrfjprog.py).

#include "hwio/device/profile.h"
#include "hwio/firmware/designated_firmware.h"
#include "nordic_families.h"
#include "profiles.h"
#include "stm32_parts.h"

#include <QtTranslation>

#include <array>
#include <optional>
#include <string_view>

namespace hwio::device::profiles {

namespace {

// FICR INFO.PART values and J-Link device names. The nRF9151 reports 0x9120 (py-hardwario maps
// the nrfjprog name NRF9120_xxAA to the J-Link name NRF9151_XXCA).
constexpr std::array appParts{
    ChipPart{.part = 0x52840,
             .displayName = "nRF52840",
             .jlinkDevice = "NRF52840_xxAA",
             .stm32 = std::nullopt,
             .id = "",
             .hintSourceText = "",
             .designatedFirmware = std::nullopt,
             .flash = std::nullopt,
             .ram = std::nullopt,
             .uicrDebugOpen = std::nullopt},
};
constexpr std::array ltePartsList{
    ChipPart{.part = 0x9120,
             .displayName = "nRF9151",
             .jlinkDevice = "NRF9151_XXCA",
             .stm32 = std::nullopt,
             .id = "",
             .hintSourceText = "",
             .designatedFirmware = std::nullopt,
             .flash = std::nullopt,
             .ram = std::nullopt,
             .uicrDebugOpen = std::nullopt},
    ChipPart{.part = 0x9160,
             .displayName = "nRF9160",
             .jlinkDevice = "NRF9160_xxAA",
             .stm32 = std::nullopt,
             .id = "",
             .hintSourceText = "",
             .designatedFirmware = std::nullopt,
             .flash = std::nullopt,
             .ram = std::nullopt,
             .uicrDebugOpen = std::nullopt},
};

// Connection guides (ADR-0077). ADR-0501: the cable is the 10-pin 1.27 mm flat cable of the J-Link
// 9-pin Cortex-M adapter; its red wire is pin 1, marked on the board by a white dot next to each
// CHESTER programming connector (APP, LTE, LRW), so every cable step says where the red wire goes.
constexpr std::array appGuide{
    ConnectionGuideStep{
        .id = "cable",
        .illustrationSlot = "chester-app-cable",
        .titleSourceText = QT_TRANSLATE_NOOP("hwio::device", "Cable"),
        .bodySourceText = QT_TRANSLATE_NOOP(
            "hwio::device",
            "Connect the J-Link flat cable to the programming connector of the application MCU. "
            "The red wire goes on the side of the white dot."),
    },
};
constexpr std::array lteGuide{
    ConnectionGuideStep{
        .id = "cable",
        .illustrationSlot = "chester-lte-cable",
        .titleSourceText = QT_TRANSLATE_NOOP("hwio::device", "Cable"),
        .bodySourceText = QT_TRANSLATE_NOOP(
            "hwio::device",
            "Connect the J-Link flat cable to the programming connector of the LTE MCU. "
            "The red wire goes on the side of the white dot."),
    },
};

// Plan 0040 (ADR-0352): the LoRaWAN module (Murata Type ABZ) has its own SWD connector; it answers
// only while the application MCU is held (reset + halt).
constexpr std::array lrwGuide{
    ConnectionGuideStep{
        .id = "cable",
        .illustrationSlot = "chester-lrw-cable",
        .titleSourceText = QT_TRANSLATE_NOOP("hwio::device", "Cable"),
        .bodySourceText = QT_TRANSLATE_NOOP(
            "hwio::device",
            "Connect the J-Link to the programming connector of the LoRaWAN module. "
            "The red wire goes on the side of the white dot."),
    },
};

// BLE (ADR-0089, plan 0011 decisions Q8): the Zephyr shell over the Nordic UART Service.
constexpr std::array blePairingGuide{
    ConnectionGuideStep{
        .id = "bluetooth",
        .illustrationSlot = "ble-enable",
        .titleSourceText = QT_TRANSLATE_NOOP("hwio::device", "Bluetooth"),
        .bodySourceText = QT_TRANSLATE_NOOP(
            "hwio::device", "Make sure the device is powered and its Bluetooth is on."),
    },
    ConnectionGuideStep{
        .id = "pair",
        .illustrationSlot = "ble-pair-os",
        .titleSourceText = QT_TRANSLATE_NOOP("hwio::device", "Pairing"),
        .bodySourceText = QT_TRANSLATE_NOOP(
            "hwio::device", "When the system asks for the passkey, enter it in the system dialog."),
    },
};

// ADR-0165: the LTE firmware HARDWARIO supports for CHESTER (docs.hardwario.com, "LTE Modem over
// J-Link"); SHA-256 measured 2026-10-20. A new version is a profile change in a release.
constexpr firmware::DesignatedFirmware lteFirmware{
    .name = "HARDWARIO LTE firmware",
    .version = "1.7.0",
    .url = "https://docs.hardwario.com/download/hio-chester-lte-v1.7.0.zip",
    .sha256 =
        firmware::sha256FromHex("95d301a11738bcd9a9df4726159361d64fd8f681c3546f479d46b49f4bf0fe49"),
    .kind = firmware::FirmwareKind::LteBundle,
    .cacheTag = "lte",
};

// ADR-0278: the prepared firmware of the LoRaWAN module - hardwario/lora-modem v1.4.1, the CHESTER
// build (BSD-3-Clause; downloaded, not distributed). SHA-256 measured 2026-11-06 (310 263 B, Intel
// HEX, flash records 0x08000000-0x0801AEC8). The GitHub asset URL redirects to
// *.githubusercontent.com (ADR-0281 D2). Cached as lrw-<sha256>.hex.
constexpr firmware::DesignatedFirmware loraModemFirmware{
    .name = "lora-modem for CHESTER",
    .version = "1.4.1",
    .url = "https://github.com/hardwario/lora-modem/releases/download/v1.4.1/"
           "lora-modem-1.4.1.chester.hex",
    .sha256 =
        firmware::sha256FromHex("e9215b222b68092c33d9a31330bdec6ebea1afaf1cd1844f74cd8745c46ff2e6"),
    .kind = firmware::FirmwareKind::AppHex,
    .cacheTag = "lrw",
};

// ADR-0167: the documentation list of application firmware, English first (the fallback).
constexpr std::array firmwareDocs{
    LocalizedUrl{.language = "en",
                 .url =
                     "https://docs.hardwario.com/chester/catalog-applications/catalog-applications/"
                     "#application-firmware"},
    LocalizedUrl{
        .language = "cs",
        .url = "https://docs.hardwario.com/cs/chester/catalog-applications/catalog-applications/"
               "#application-firmware"},
};

// ADR-0186: shell commands with secret arguments (chester-sdk ctr_lrw, ctr_lrw_v2, ctr_lte,
// ctr_lte_v2, ctr_ble shell configs); commands that only print secrets are not listed.
constexpr std::array<std::string_view, 6> appSensitiveCommands{
    "lrw config appkey",   "lrw config nwkskey",  "lrw config appskey",
    "lte config username", "lte config password", "ble config passkey",
};

// Plan 0028 (U2, ADR-0186 amendment): secrets printed by chester-sdk ctr_info_shell.c (`info show`,
// `info claim-token`, `info ble-passkey`).
constexpr std::array<std::string_view, 2> appSensitiveOutput{"claim token", "ble passkey"};

// Plan 0063 (ADR-0440, D1): the commands of the device information file, in this order.
constexpr std::array<std::string_view, 2> infoFileCommands{"info show", "config show"};

// Plan 0073 C3 (ADR-0486, O1: confirmed against the device's `help` before the release, H2): what
// users type to restart the device.
constexpr std::array commandAliases{
    CommandAlias{.typed = "reboot", .use = "kernel reboot cold"},
    CommandAlias{.typed = "restart", .use = "kernel reboot cold"},
    CommandAlias{.typed = "reset", .use = "kernel reboot cold"},
};

constexpr std::array chesterTargets{
    // Application MCU: the RTT console of `hwio chester app console` / `command`.
    TargetProfile{.id = "app",
                  .displayName = QT_TRANSLATE_NOOP("hwio::device", "application"),
                  .jlinkDevice = "NRF52840_xxAA",
                  .rttTerminal = "Terminal",
                  .rttLogger = "Logger",
                  .hashPrefixIsLog = true,
                  .defaultSpeedKhz = std::nullopt, // automatic (ADR-0090)
                  .defaultLatencyMs = 50,
                  .minTargetMillivolts = 1000,
                  .parts = appParts,
                  .chipFamily = nrf52Family,
                  .flash = {.start = 0x00000000, .end = 0x00100000},
                  .uicr = {.start = 0x10001000, .end = 0x10002000},
                  .pibOffset = 0x80,
                  .pibErasableWithUicr = true,
                  .recoverImage = RecoverImage::None,
                  .defaultErase = EraseScope::Code,
                  .connectionGuide = appGuide,
                  .ram = {.start = 0x20000000, .end = 0x20040000},
                  .peripherals = nordicPeripherals,
                  .writeDenied = nrf52WriteDenied,
                  // The RTT shell prompt is not confirmed on hardware yet (open question 25):
                  // empty = send_command uses the silence rule (ADR-0104).
                  .shellPrompt = "",
                  .designatedFirmware = std::nullopt,
                  .sensitiveCommandPrefixes = appSensitiveCommands,
                  .sensitiveOutputKeys = appSensitiveOutput,
                  .resetReason = std::nullopt,
                  .vendor = ChipVendor::Nordic,
                  .stm32 = std::nullopt,
                  .dataEeprom = std::nullopt,
                  .modemFirmware = false,
                  .supported = true,
                  // ADR-0424: buffers 0 / 1 only after "Terminal" has been missing for 5 s
                  // (a stale control block of the previous firmware; the bootloader's block,
                  // replaced within about one retry, is still skipped by name).
                  .rttTerminalIndexFallback = 0,
                  .rttLoggerIndexFallback = 1,
                  .rttLateIndexFallback = true},
    // LTE modem MCU (nRF9151 or nRF9160). Programming only; no RTT console. Connected with the
    // first part's J-Link name, then with the exact part's name (to confirm in Phase 0). The PIB
    // lies in the UICR OTP area, which a UICR erase does not touch.
    TargetProfile{.id = "lte",
                  .displayName = QT_TRANSLATE_NOOP("hwio::device", "LTE"),
                  .jlinkDevice = "NRF9151_XXCA",
                  .rttTerminal = "",
                  .rttLogger = "",
                  .hashPrefixIsLog = false,
                  .defaultSpeedKhz = std::nullopt, // automatic (ADR-0090)
                  .defaultLatencyMs = 50,
                  .minTargetMillivolts = 1000,
                  .parts = ltePartsList,
                  .chipFamily = nrf91Family,
                  .flash = {.start = 0x00000000, .end = 0x00100000},
                  .uicr = {.start = 0x00FF8000, .end = 0x00FF9000},
                  .pibOffset = 0x108,
                  .pibErasableWithUicr = false,
                  .recoverImage = RecoverImage::Nrf91DisableApProtect,
                  .defaultErase = EraseScope::All,
                  .connectionGuide = lteGuide,
                  .ram = {.start = 0x20000000, .end = 0x20040000},
                  .peripherals = nordicPeripherals,
                  .writeDenied = nrf91WriteDenied,
                  .shellPrompt = "", // no RTT console
                  .designatedFirmware = lteFirmware,
                  .sensitiveCommandPrefixes = {},
                  .sensitiveOutputKeys = {},
                  // nRF9160 / nRF9151 POWER.RESETREAS (secure alias), bit 0 RESETPIN. HIL H5: the
                  // CHESTER application firmware pin-resets the LTE MCU when it does not answer.
                  .resetReason = ResetReasonRegister{.address = 0x50005400, .pinMask = 0x1},
                  .vendor = ChipVendor::Nordic,
                  .stm32 = std::nullopt,
                  .dataEeprom = std::nullopt,
                  .modemFirmware = true, // the LTE modem firmware (nRF Util, ADR-0016)
                  .supported = true,
                  .rttTerminalIndexFallback = std::nullopt,
                  .rttLoggerIndexFallback = std::nullopt},
    // LoRaWAN module (plan 0040, ADR-0274, ADR-0352): Murata Type ABZ = STM32L072CZ, the shared
    // curated part. Programming only; no RTT console (the console target stays `app`, ADR-0233).
    stm32Target(stm32PartIndex("stm32l0-cat5-192k"), "lrw",
                QT_TRANSLATE_NOOP("hwio::device", "LoRaWAN module"), lrwGuide, loraModemFirmware),
};

// Plan 0028 (ADR-0200): console file names are parsed back by splitting at '-' (the retention's
// session key); a profile id never contains one.
constexpr std::string_view chesterId = "chester";
static_assert(chesterId.find('-') == std::string_view::npos, "profile ids contain no '-'");

} // namespace

constinit const DeviceProfile chester{
    .id = chesterId,
    .displayName = "CHESTER",
    .targets = chesterTargets,
    .firmwareCatalogUrl = "https://firmware.hardwario.com/chester",
    .powerHintSourceText =
        QT_TRANSLATE_NOOP("hwio::device", "Power CHESTER with batteries or the USB-C power input."),
    .ble =
        BleProfile{
            .namePattern = "CHESTER",
            .serviceUuid = "6e400001-b5a3-f393-e0a9-e50e24dcca9e",
            .rxUuid = "6e400002-b5a3-f393-e0a9-e50e24dcca9e",
            .txUuid = "6e400003-b5a3-f393-e0a9-e50e24dcca9e",
            .shellPrompt = "bt_nus:~$ ",
            .consoleTargetId = "app",
            .passkeyHintSourceText = QT_TRANSLATE_NOOP(
                "hwio::device",
                "The passkey is 123456 unless it was changed when the device was configured."),
            .pairingGuide = blePairingGuide,
            .defaultPasskey = "123456",
        },
    .firmwareDocsUrl = firmwareDocs,
    .infoFileCommands = infoFileCommands,
    .commandAliases = commandAliases};

} // namespace hwio::device::profiles
