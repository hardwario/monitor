// The generic "Nordic chip" device (plan/features/0057, ADR-0395, ADR-0397): one target per
// py-hardwario `hardwario device` family; the exact part comes from FICR INFO.PART, with its own
// flash, RAM and J-Link device name. Step 1 ships nRF52 and nRF91; nRF51, nRF53, nRF54H and nRF54L
// are registered without support (target.family_not_supported) until their hardware check.
//
// Parts (ADR-0395): FICR INFO.PART values from the nrfx MDK 8.76.1, J-Link names from the J-Link
// 9.84 device list, flash / RAM from the MDK's <part>_memory.h; to confirm in plan 0057 Phase 0.
// Not listed until Phase 0 (they answer target.unknown_part):
//   - 0x52832: nRF52832_xxAA (512 KiB) and nRF52832_xxAB (256 KiB) share the part number; how to
//     tell them apart (INFO.VARIANT or INFO.FLASH) is P0.1.
//   - nRF9161 / nRF9131: the value they report at 0x00FF0140 is unknown (A9, P0.2).

#include "hwio/device/profile.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/hw/jlink/programmer.h"
#include "nordic_families.h"
#include "profiles.h"

#include <QtTranslation>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace hwio::device::profiles {

namespace {

constexpr std::uint32_t kib = 1024;
constexpr std::uint32_t nrfRamStart = 0x20000000;

constexpr firmware::AddressRange flashKib(std::uint32_t size) {
    return firmware::AddressRange{.start = 0, .end = std::uint64_t{size} * kib};
}
constexpr firmware::AddressRange ramKib(std::uint32_t size) {
    return firmware::AddressRange{.start = nrfRamStart,
                                  .end = nrfRamStart + (std::uint64_t{size} * kib)};
}

// ADR-0399 (D9): UICR.APPROTECT of every nRF52 part, field PALL (bits 7:0); HwDisabled = 0x5A
// ("hardware disable ... for devices where access port protection is controlled by hardware and
// software", nrfx MDK 8.76.1 nrf52*_bitfields.h). Written only on hardened revisions, which the
// MDK's nrf52_configuration_249() (nrf52_erratas.h) tells by FICR 0x10000130 / 0x10000134; the
// revisions below are the ones it lists as not hardened (every other revision is hardened).
constexpr std::uint32_t nrf52UicrApProtect = 0x10001208;
constexpr std::uint32_t nrf52ApProtectHwDisabled = 0x5A;
constexpr std::uint32_t nrf52FicrConfig = 0x10000130;
constexpr std::uint32_t nrf52FicrRevision = 0x10000134;
constexpr std::array<std::uint32_t, 5> nrf52840Unhardened{0x00, 0x01, 0x02, 0x03, 0x04};
constexpr std::array<std::uint32_t, 1> nrf52833Unhardened{0x00};
constexpr std::array<std::uint32_t, 3> nrf52820Unhardened{0x00, 0x01, 0x02};
constexpr std::array<std::uint32_t, 1> nrf52811Unhardened{0x00};
constexpr std::array<std::uint32_t, 2> nrf52810Unhardened{0x00, 0x01};
constexpr std::array<std::uint32_t, 1> nrf52805Unhardened{0x00};

constexpr UicrUnlockWord nrf52DebugOpen(std::uint32_t configValue,
                                        std::span<const std::uint32_t> unhardened) {
    return UicrUnlockWord{.address = nrf52UicrApProtect,
                          .value = nrf52ApProtectHwDisabled,
                          .mask = 0xFF,
                          .hardenedWhen =
                              HardenedApProtectRule{.configAddress = nrf52FicrConfig,
                                                    .configValue = configValue,
                                                    .revisionAddress = nrf52FicrRevision,
                                                    .unhardenedRevisions = unhardened}};
}

constexpr ChipPart nordicPart(std::uint32_t part, std::string_view name, std::string_view jlink,
                              std::optional<firmware::AddressRange> flash,
                              std::optional<firmware::AddressRange> ram,
                              std::optional<UicrUnlockWord> debugOpen) {
    return ChipPart{.part = part,
                    .displayName = name,
                    .jlinkDevice = jlink,
                    .stm32 = std::nullopt,
                    .id = "",
                    .hintSourceText = "",
                    .designatedFirmware = std::nullopt,
                    .flash = flash,
                    .ram = ram,
                    .uicrDebugOpen = debugOpen};
}

// The first part is the largest (its J-Link name connects before the identify; the target's
// flash / RAM are its ranges).
constexpr std::array nrf52Parts{
    nordicPart(0x52840, "nRF52840", "nRF52840_xxAA", std::nullopt, std::nullopt,
               nrf52DebugOpen(0x08, nrf52840Unhardened)),
    nordicPart(0x52833, "nRF52833", "nRF52833_xxAA", flashKib(512), ramKib(128),
               nrf52DebugOpen(0x0D, nrf52833Unhardened)),
    nordicPart(0x52820, "nRF52820", "nRF52820_xxAA", flashKib(256), ramKib(32),
               nrf52DebugOpen(0x10, nrf52820Unhardened)),
    nordicPart(0x52811, "nRF52811", "nRF52811_xxAA", flashKib(192), ramKib(24),
               nrf52DebugOpen(0x0E, nrf52811Unhardened)),
    nordicPart(0x52810, "nRF52810", "nRF52810_xxAA", flashKib(192), ramKib(24),
               nrf52DebugOpen(0x0A, nrf52810Unhardened)),
    nordicPart(0x52805, "nRF52805", "nRF52805_xxAA", flashKib(192), ramKib(24),
               nrf52DebugOpen(0x0F, nrf52805Unhardened)),
};

// ADR-0399 (D9): the nRF9120 die (nRF9151) UICR.APPROTECT HwUnprotected = 0x50FA50FA, every
// revision (nrf9120_bitfields.h); the nRF9160's "unprotected" is the erased value: nothing.
constexpr UicrUnlockWord nrf9120DebugOpen{
    .address = 0x00FF8000, .value = 0x50FA50FA, .mask = 0xFFFFFFFF, .hardenedWhen = std::nullopt};

// The nRF9151 reports 0x9120 at 0x00FF0140, as on CHESTER (py-hardwario maps NRF9120_xxAA to the
// J-Link name NRF9151_XXCA). Both parts have 1 MiB of flash (the target's).
constexpr std::array nrf91Parts{
    nordicPart(0x9120, "nRF9151", "nRF9151_xxCA", std::nullopt, std::nullopt, nrf9120DebugOpen),
    nordicPart(0x9160, "nRF9160", "nRF9160_xxAA", std::nullopt, std::nullopt, std::nullopt),
};

constexpr std::array chipGuide{
    ConnectionGuideStep{
        .id = "cable",
        .illustrationSlot = "nrf-swd-cable",
        .titleSourceText = QT_TRANSLATE_NOOP("hwio::device", "Cable"),
        .bodySourceText = QT_TRANSLATE_NOOP(
            "hwio::device",
            "Connect the J-Link to the SWD pins of the chip: SWDIO, SWCLK, GND and VTref."),
    },
};

// A shipped family: the CHESTER family data (nordic_families.h), RTT by name with the buffer 0 / 1
// fallback (ADR-0398), no HARDWARIO firmware assumed (hashPrefixIsLog false, ADR-0403 g), the
// code-only erase by default (ADR-0403 a), automatic speed (ADR-0403 f).
consteval TargetProfile familyTarget(std::string_view id, std::string_view displayName,
                                     std::span<const ChipPart> parts, jlink::ChipFamily family,
                                     firmware::AddressRange uicr, std::uint32_t pibOffset,
                                     bool pibErasableWithUicr, RecoverImage recoverImage,
                                     std::span<const firmware::AddressRange> writeDenied,
                                     bool modemFirmware) {
    return TargetProfile{.id = id,
                         .displayName = displayName,
                         .jlinkDevice = parts.front().jlinkDevice,
                         .rttTerminal = "Terminal",
                         .rttLogger = "Logger",
                         .hashPrefixIsLog = false,
                         .defaultSpeedKhz = std::nullopt, // automatic (ADR-0090)
                         .defaultLatencyMs = 50,
                         .minTargetMillivolts = 1000,
                         .parts = parts,
                         .chipFamily = family,
                         .flash = {.start = 0x00000000, .end = 0x00100000},
                         .uicr = uicr,
                         .pibOffset = pibOffset,
                         .pibErasableWithUicr = pibErasableWithUicr,
                         .recoverImage = recoverImage,
                         .defaultErase = EraseScope::Code,
                         .connectionGuide = chipGuide,
                         .ram = {.start = nrfRamStart, .end = 0x20040000},
                         .peripherals = nordicPeripherals,
                         .writeDenied = writeDenied,
                         .shellPrompt = "",
                         .designatedFirmware = std::nullopt,
                         .sensitiveCommandPrefixes = {},
                         .sensitiveOutputKeys = {},
                         .resetReason = std::nullopt,
                         .vendor = ChipVendor::Nordic,
                         .stm32 = std::nullopt,
                         .dataEeprom = std::nullopt,
                         .modemFirmware = modemFirmware,
                         .supported = true,
                         .rttTerminalIndexFallback = 0,
                         .rttLoggerIndexFallback = 1};
}

// A registered family without support yet (ADR-0397): no parts, no J-Link name, no memory, no
// console (only the neutral cabling guide); DeviceSession refuses it with
// target.family_not_supported.
consteval TargetProfile unsupportedTarget(std::string_view id, std::string_view displayName,
                                          jlink::ChipFamily family) {
    return TargetProfile{.id = id,
                         .displayName = displayName,
                         .jlinkDevice = "",
                         .rttTerminal = "",
                         .rttLogger = "",
                         .hashPrefixIsLog = false,
                         .defaultSpeedKhz = std::nullopt,
                         .defaultLatencyMs = 50,
                         .minTargetMillivolts = 1000,
                         .parts = {},
                         .chipFamily = family,
                         .flash = {},
                         .uicr = {},
                         .pibOffset = 0,
                         .pibErasableWithUicr = false,
                         .recoverImage = RecoverImage::None,
                         .defaultErase = EraseScope::Code,
                         .connectionGuide = chipGuide,
                         .ram = {},
                         .peripherals = {},
                         .writeDenied = {},
                         .shellPrompt = "",
                         .designatedFirmware = std::nullopt,
                         .sensitiveCommandPrefixes = {},
                         .sensitiveOutputKeys = {},
                         .resetReason = std::nullopt,
                         .vendor = ChipVendor::Nordic,
                         .stm32 = std::nullopt,
                         .dataEeprom = std::nullopt,
                         .modemFirmware = false,
                         .supported = false,
                         .rttTerminalIndexFallback = std::nullopt,
                         .rttLoggerIndexFallback = std::nullopt};
}

// Shipped families first: the first target is the profile's default (consoleTargetId()).
// nRF52: UICR and the PIB at UICR + 0x80 as the CHESTER application MCU (py-hardwario
// get_uicr_pib_address() NRF52); nRF91: as the CHESTER LTE MCU (PIB in the UICR OTP area,
// recovered with the disable-AP-protect image, ADR-0039).
constexpr std::array nrfTargets{
    familyTarget("nrf52", QT_TRANSLATE_NOOP("hwio::device", "nRF52"), nrf52Parts, nrf52Family,
                 {.start = 0x10001000, .end = 0x10002000}, 0x80, true, RecoverImage::None,
                 nrf52WriteDenied, false),
    familyTarget("nrf91", QT_TRANSLATE_NOOP("hwio::device", "nRF91"), nrf91Parts, nrf91Family,
                 {.start = 0x00FF8000, .end = 0x00FF9000}, 0x108, false,
                 RecoverImage::Nrf91DisableApProtect, nrf91WriteDenied, true),
    unsupportedTarget("nrf51", QT_TRANSLATE_NOOP("hwio::device", "nRF51"), nrf51Family),
    unsupportedTarget("nrf53", QT_TRANSLATE_NOOP("hwio::device", "nRF53"), nrf53Family),
    unsupportedTarget("nrf54h", QT_TRANSLATE_NOOP("hwio::device", "nRF54H"), nrf54hFamily),
    unsupportedTarget("nrf54l", QT_TRANSLATE_NOOP("hwio::device", "nRF54L"), nrf54lFamily),
};

// Plan 0028 (ADR-0200): profile ids contain no '-'.
constexpr std::string_view nrfId = "nrf";
static_assert(nrfId.find('-') == std::string_view::npos, "profile ids contain no '-'");

// Plan 0057 (Bounds): at most 16 parts per family.
static_assert(nrf52Parts.size() <= 16 && nrf91Parts.size() <= 16);

} // namespace

constinit const DeviceProfile nrf{
    .id = nrfId,
    .displayName = QT_TRANSLATE_NOOP("hwio::device", "Nordic chip"),
    .targets = nrfTargets,
    // ADR-0403 (b): a 32-hex ID is looked up in the CHESTER catalog, as py-hardwario does.
    .firmwareCatalogUrl = "https://firmware.hardwario.com/chester",
    .powerHintSourceText = QT_TRANSLATE_NOOP(
        "hwio::device", "Power the board of the chip; the J-Link measures its voltage on VTref."),
    .ble = std::nullopt,
    .firmwareDocsUrl = {}};

} // namespace hwio::device::profiles
