#pragma once

// The Nordic MCU families (plan/features/0057, ADR-0395): FICR / CTRL-AP data and the memory-write
// ranges, defined once and shared by the CHESTER targets (`app` = nRF52, `lte` = nRF91) and the
// generic "Nordic chip" profile (`nrf`). Constant-initialized data (ADR-0032); inline constexpr,
// so every user refers to the same objects (as stm32_parts.h).
//
// Step 1 (ADR-0397) ships nRF52 and nRF91. The other families have a name only: their CTRL-AP
// indexes, identification and unlock are unverified (plan 0057 assumptions A1-A6) and are filled
// after each family's own hardware check; until then their targets are `supported = false`.

#include "hwio/firmware/firmware_image.h"
#include "hwio/hw/jlink/programmer.h"

#include <array>
#include <string_view>

namespace hwio::device::profiles {

// FICR / CTRL-AP (nRF52840 and nRF91 product specifications; AP indexes and CTRL-AP IDR values to
// confirm in Phase 0). The masked IDRs are equal (a Nordic CTRL-AP); the AP index (1 / 4) is the
// family discriminator (review R15).
inline constexpr jlink::ChipFamily nrf52Family{.name = "nRF52",
                                               .ficrPart = 0x10000100,
                                               .ficrVariant = 0x10000104,
                                               .ctrlApIndex = 1,
                                               .ctrlApIdr = 0x02880000,
                                               .identification =
                                                   jlink::ChipIdentification::FicrPart,
                                               .recoverKind = jlink::RecoverKind::CtrlApEraseAll};
inline constexpr jlink::ChipFamily nrf91Family{.name = "nRF91",
                                               .ficrPart = 0x00FF0140,
                                               .ficrVariant = 0x00FF0144,
                                               .ctrlApIndex = 4,
                                               .ctrlApIdr = 0x12880000,
                                               .identification =
                                                   jlink::ChipIdentification::FicrPart,
                                               .recoverKind = jlink::RecoverKind::CtrlApEraseAll};

// Families not shipped yet (ADR-0397): the name only (logs, error texts). FICR, CTRL-AP and the
// identification / recover kinds come with each family's hardware check (plan 0057 step 2); a
// target using one of these is `supported = false` and is never identified or recovered.
consteval jlink::ChipFamily unsupportedFamily(std::string_view name) {
    return jlink::ChipFamily{.name = name,
                             .ficrPart = 0,
                             .ficrVariant = 0,
                             .ctrlApIndex = 0,
                             .ctrlApIdr = 0,
                             .identification = jlink::ChipIdentification::FicrPart,
                             .recoverKind = jlink::RecoverKind::None};
}
inline constexpr jlink::ChipFamily nrf51Family = unsupportedFamily("nRF51");
inline constexpr jlink::ChipFamily nrf53Family = unsupportedFamily("nRF53");
inline constexpr jlink::ChipFamily nrf54hFamily = unsupportedFamily("nRF54H");
inline constexpr jlink::ChipFamily nrf54lFamily = unsupportedFamily("nRF54L");

// M6 (plan/features/0013, ADR-0099): RAM and peripheral ranges for memory writes (reads are
// unrestricted, ADR-0160), half-open. Confirmed by the user (plan 0013, decisions during
// implementation); from the Nordic product specifications: nRF52840 and nRF9160 / nRF9151 have 256
// KiB of RAM at 0x20000000; the APB / AHB peripherals lie in 0x40000000-0x5FFFFFFF (on nRF91 incl.
// the secure 0x5xxxxxxx and non-secure 0x4xxxxxxx aliases); the Cortex-M Private Peripheral Bus is
// 0xE0000000-0xE00FFFFF. (Not re-fetched from the specifications offline; to recheck on hardware in
// E3.)
inline constexpr std::array nordicPeripherals{
    firmware::AddressRange{.start = 0x40000000, .end = 0x60000000},
    firmware::AddressRange{.start = 0xE0000000, .end = 0xE0100000},
};

// ADR-0160: memory writes never touch the flash controller (NVMC): its ERASEALL, ERASEUICR and
// ERASEPAGE tasks (and CONFIG, which enables erase-by-write) would wipe flash, UICR and the PIB.
// Sources: the "Instantiation" tables of the Nordic product specifications (nRF52840 PS, memory
// chapter: NVMC = peripheral ID 30 at 0x4001E000; nRF9160 PS, memory chapter: NVMC = ID 57,
// secure 0x50039000 with the non-secure alias 0x40039000; nRF9151 assumed identical) and their
// "Peripheral interface" chapter: every peripheral ID owns one 4 KiB slot (0x40000000 + ID *
// 0x1000; on nRF91 also 0x50000000 + ID * 0x1000), so the whole slot is denied. Written offline
// from memory of those documents: TO BE CONFIRMED against the current PS versions (and on hardware
// in E3).
// ADR-0164: on both targets also the Cortex-M FPB [0xE0002000, 0xE0003000) (Flash Patch remap) and
// the System Control Space [0xE000E000, 0xE000F000) (SCB->VTOR, NVIC STIR / ISPR, the debug
// registers DHCSR / DCRSR / DCRDR): through them a write could make the CPU run code of the
// client's choice (ARMv7-M / ARMv8-M Architecture Reference Manual, system address map). RAM
// stays writable, so memory-write can still run code (documented in the tool and CLI help).
inline constexpr firmware::AddressRange cortexFpbRange{.start = 0xE0002000, .end = 0xE0003000};
inline constexpr firmware::AddressRange cortexScsRange{.start = 0xE000E000, .end = 0xE000F000};
inline constexpr std::array nrf52WriteDenied{
    firmware::AddressRange{.start = 0x4001E000, .end = 0x4001F000}, // NVMC
    cortexFpbRange,
    cortexScsRange,
};
inline constexpr std::array nrf91WriteDenied{
    firmware::AddressRange{.start = 0x40039000, .end = 0x4003A000}, // NVMC (non-secure alias)
    firmware::AddressRange{.start = 0x50039000, .end = 0x5003A000}, // NVMC (secure)
    cortexFpbRange,
    cortexScsRange,
};

} // namespace hwio::device::profiles
