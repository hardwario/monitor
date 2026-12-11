#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/console_line.h"
#include "hwio/device/console_redaction.h"
#include "hwio/device/profile.h"
#include "hwio/firmware/designated_firmware.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/hw/jlink/programmer.h"

#include <QString>
#include <QStringLiteral>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace {

using hwio::device::ProfileRegistry;

TEST(Profiles, ChesterIsRegistered) {
    const hwio::device::DeviceProfile* chester = ProfileRegistry::find("chester");
    ASSERT_NE(chester, nullptr);
    EXPECT_EQ(chester->displayName, "CHESTER");
    EXPECT_EQ(ProfileRegistry::find("nope"), nullptr);
    ASSERT_EQ(ProfileRegistry::all().size(), 3U); // plan 0039: + stm32, plan 0057: + nrf
    EXPECT_EQ(ProfileRegistry::all().front(), chester);
}

// Plan 0028 (review round 1, R8): console file names are split at '-' (the retention's session
// key, ADR-0200): no registered profile id contains one (also a static_assert in chester.cpp).
TEST(Profiles, NoProfileIdContainsADash) {
    for (const hwio::device::DeviceProfile* profile : ProfileRegistry::all()) {
        ASSERT_NE(profile, nullptr);
        EXPECT_EQ(profile->id.find('-'), std::string_view::npos) << profile->id;
        EXPECT_FALSE(profile->id.empty());
    }
}

// Plan 0028 (U2): the secrets `info show` prints are the CHESTER app's sensitive output keys.
TEST(Profiles, ChesterSensitiveOutputKeys) {
    const auto keys = hwio::device::sensitiveOutputKeysOf("chester", "app");
    ASSERT_EQ(keys.size(), 2U);
    EXPECT_TRUE(hwio::device::matchSensitiveOutput("claim token: x", keys));
    EXPECT_TRUE(hwio::device::matchSensitiveOutput("ble-passkey: 1", keys));
    EXPECT_EQ(hwio::device::matchSensitiveOutput(" Claim Token : x", keys).value_or(""),
              "Claim Token");
    EXPECT_FALSE(hwio::device::matchSensitiveOutput("serial number: 1", keys));
    EXPECT_FALSE(hwio::device::matchSensitiveOutput("claim token", keys));
    EXPECT_TRUE(hwio::device::sensitiveOutputKeysOf("chester", "lte").empty());
}

// Plan 0059 (ADR-0416): secrets printed without a colon, and the remote refusal rules.
TEST(Profiles, SensitiveOutputPrefixesAndRemoteRefusal) {
    using hwio::device::matchSensitiveOutputPrefix;
    constexpr std::array<std::string_view, 1> prefixes{"config secret-key"};
    EXPECT_EQ(matchSensitiveOutputPrefix("config secret-key 00112233", prefixes).value_or(""),
              "config secret-key");
    EXPECT_TRUE(matchSensitiveOutputPrefix("\x1b[1;32mconfig  secret-key 00", prefixes));
    EXPECT_FALSE(matchSensitiveOutputPrefix("config secret-keys 00", prefixes));
    EXPECT_FALSE(matchSensitiveOutputPrefix("config serial-number 1", prefixes));
    EXPECT_FALSE(matchSensitiveOutputPrefix("config secret-key 00", {}));

    constexpr std::array<std::string_view, 1> sensitive{"config secret-key"};
    constexpr std::array<std::string_view, 1> setters{"config serial-number"};
    constexpr std::array<std::string_view, 1> refused{"settings erase"};
    hwio::device::TargetProfile target =
        *hwio::device::findTarget(hwio::device::genericConsoleProfile(), "app");
    target.sensitiveCommandPrefixes = sensitive;
    target.remoteRefusedSetters = setters;
    target.remoteRefusedCommands = refused;
    // Without refuseRemoteSensitive a sensitive command passes (CHESTER's behaviour).
    EXPECT_FALSE(hwio::device::refusedFromRemote(target, "config secret-key 00"));
    target.refuseRemoteSensitive = true;
    EXPECT_TRUE(hwio::device::refusedFromRemote(target, "config secret-key 00"));
    EXPECT_TRUE(hwio::device::refusedFromRemote(target, "  config\tsecret-key 00 11"));
    EXPECT_FALSE(hwio::device::refusedFromRemote(target, "config secret-key")); // a read
    EXPECT_FALSE(hwio::device::refusedFromRemote(target, "config secret-key   "));
    EXPECT_TRUE(hwio::device::refusedFromRemote(target, "config serial-number 42"));
    EXPECT_FALSE(hwio::device::refusedFromRemote(target, "config serial-number"));
    EXPECT_TRUE(hwio::device::refusedFromRemote(target, "settings erase"));
    EXPECT_TRUE(hwio::device::refusedFromRemote(target, "settings erase now"));
    EXPECT_FALSE(hwio::device::refusedFromRemote(target, "settings show"));
    EXPECT_FALSE(hwio::device::refusedFromRemote(target, "config show"));
    // CHESTER refuses nothing (plan 0059 D-10: its behaviour is unchanged).
    const auto* chesterApp = hwio::device::findTarget(*ProfileRegistry::find("chester"), "app");
    ASSERT_NE(chesterApp, nullptr);
    EXPECT_FALSE(hwio::device::refusedFromRemote(*chesterApp, "lte config password secret"));
    EXPECT_TRUE(chesterApp->sensitiveOutputPrefixes.empty());
}

// Plan 0059 (ADR-0415): the neutral console profile of remote tabs is not a registered device.
TEST(Profiles, GenericConsoleProfileIsNotRegistered) {
    const hwio::device::DeviceProfile& generic = hwio::device::genericConsoleProfile();
    EXPECT_EQ(generic.id, "generic");
    EXPECT_EQ(ProfileRegistry::find("generic"), nullptr);
    for (const hwio::device::DeviceProfile* profile : ProfileRegistry::all()) {
        EXPECT_NE(profile, &generic);
    }
    EXPECT_EQ(hwio::device::consoleTargetId(generic), "app");
    const auto* app = hwio::device::findTarget(generic, "app");
    ASSERT_NE(app, nullptr);
    EXPECT_FALSE(app->rttTerminal.empty()); // a console (input enabled)
    EXPECT_TRUE(app->shellPrompt.empty());
    EXPECT_FALSE(app->hashPrefixIsLog);
    EXPECT_TRUE(app->sensitiveCommandPrefixes.empty());
    EXPECT_TRUE(app->sensitiveOutputKeys.empty());
    EXPECT_TRUE(generic.firmwareCatalogUrl.empty());
    EXPECT_FALSE(generic.ble.has_value());
}

// Plan 0059 (ADR-0416) in ConsoleRedaction (console files, "Save view…"): an output line that
// starts with a sensitive output prefix is written as "<prefix> <redacted>", after its prompt.
TEST(Profiles, ConsoleRedactionSensitiveOutputPrefixes) {
    using hwio::device::Channel;
    using hwio::device::ConsoleLine;
    using hwio::device::Direction;
    constexpr std::array<std::string_view, 1> prefixes{"config secret-key"};
    std::array<hwio::device::TargetProfile, 1> targets{
        *hwio::device::findTarget(hwio::device::genericConsoleProfile(), "app")};
    targets.front().sensitiveOutputPrefixes = prefixes;
    hwio::device::DeviceProfile profile = hwio::device::genericConsoleProfile();
    profile.targets = targets;
    const hwio::device::ConsoleRedaction redaction(profile, "app");
    const auto shellLine = [](Direction dir, std::string_view text) {
        ConsoleLine line;
        line.channel = Channel::Shell;
        line.dir = dir;
        line.text = std::string(text);
        return line;
    };
    const auto redacted = [&](Direction dir, std::string_view text) {
        return redaction.redacted(shellLine(dir, text)).value_or("-");
    };
    EXPECT_EQ(redacted(Direction::Out, "config secret-key 00112233"),
              "config secret-key <redacted>");
    EXPECT_EQ(redacted(Direction::Out, "uart:~$ config secret-key 00112233"),
              "uart:~$ config secret-key <redacted>");
    EXPECT_EQ(redacted(Direction::Out, "\x1b[1;32mconfig secret-key 00"),
              "config secret-key <redacted>");
    EXPECT_EQ(redacted(Direction::Out, "config serial-number 42"), "-");
    EXPECT_EQ(redacted(Direction::In, "config secret-key 00"), "-"); // an output rule
    // The same profile through the registry: not registered, nothing is redacted.
    EXPECT_FALSE(hwio::device::ConsoleRedaction("generic", "app")
                     .redacted(shellLine(Direction::Out, "config secret-key 00")));
}

// Plan 0062 (ADR-0437): a sensitive command with an argument sets a secret; without one it reads.
TEST(Profiles, ConsoleRedactionSetsSecret) {
    const hwio::device::ConsoleRedaction redaction("chester", "app");
    EXPECT_TRUE(redaction.setsSecret("lrw config appkey 0011"));
    EXPECT_TRUE(redaction.setsSecret("lte config password\tx"));
    EXPECT_FALSE(redaction.setsSecret("lrw config appkey"));
    EXPECT_FALSE(redaction.setsSecret("lrw config show"));
    EXPECT_FALSE(
        hwio::device::ConsoleRedaction("unknown", "app").setsSecret("lrw config appkey 1"));
}

TEST(Profiles, ChesterAppTarget) {
    const auto* app = hwio::device::findTarget(*ProfileRegistry::find("chester"), "app");
    ASSERT_NE(app, nullptr);
    EXPECT_EQ(app->jlinkDevice, "NRF52840_xxAA");
    EXPECT_EQ(hwio::device::targetDisplayName(*app), QStringLiteral("application"));
    EXPECT_EQ(app->rttTerminal, "Terminal");
    EXPECT_EQ(app->rttLogger, "Logger");
    EXPECT_TRUE(app->hashPrefixIsLog);
    EXPECT_FALSE(app->defaultSpeedKhz.has_value()); // automatic, as pylink (ADR-0090)
    EXPECT_EQ(app->defaultLatencyMs, 50);
    EXPECT_EQ(app->minTargetMillivolts, 1000);
}

TEST(Profiles, ChesterLteTargetIsDeclaredWithoutConsole) {
    const auto* lte = hwio::device::findTarget(*ProfileRegistry::find("chester"), "lte");
    ASSERT_NE(lte, nullptr);
    EXPECT_EQ(lte->jlinkDevice, "NRF9151_XXCA");
    EXPECT_EQ(hwio::device::targetDisplayName(*lte), QStringLiteral("LTE"));
    EXPECT_TRUE(lte->rttTerminal.empty());
    EXPECT_FALSE(lte->hashPrefixIsLog);
    EXPECT_EQ(hwio::device::findTarget(*ProfileRegistry::find("chester"), "ble"), nullptr);
}

TEST(Profiles, EveryProfileIsConsistent) {
    for (const hwio::device::DeviceProfile* profile : ProfileRegistry::all()) {
        EXPECT_FALSE(profile->id.empty());
        EXPECT_FALSE(profile->targets.empty()) << profile->id;
        for (const hwio::device::TargetProfile& target : profile->targets) {
            EXPECT_FALSE(target.displayName.empty()) << target.id;
            if (!target.supported) {
                continue; // plan 0057: checked by UnsupportedTargetsHaveNoChipData
            }
            EXPECT_FALSE(target.jlinkDevice.empty()) << target.id;
            EXPECT_GT(target.defaultSpeedKhz.value_or(1), 0) << target.id; // nullopt = auto
            EXPECT_GT(target.defaultLatencyMs, 0) << target.id;
            EXPECT_GT(target.minTargetMillivolts, 0) << target.id;
        }
    }
}

} // namespace

namespace {

// M2 (plan/features/0003, C1).
TEST(Profiles, ChesterFlashLayout) {
    const auto& chester = *ProfileRegistry::find("chester");
    EXPECT_EQ(chester.firmwareCatalogUrl, "https://firmware.hardwario.com/chester");
    const auto* app = hwio::device::findTarget(chester, "app");
    const auto* lte = hwio::device::findTarget(chester, "lte");
    ASSERT_NE(app, nullptr);
    ASSERT_NE(lte, nullptr);
    ASSERT_NE(hwio::device::findPart(*app, 0x52840), nullptr);
    EXPECT_EQ(hwio::device::findPart(*app, 0x52840)->displayName, "nRF52840");
    EXPECT_EQ(hwio::device::findPart(*app, 0x9160), nullptr);
    EXPECT_EQ(hwio::device::findPart(*lte, 0x9120)->displayName, "nRF9151");
    EXPECT_EQ(hwio::device::findPart(*lte, 0x9120)->jlinkDevice, "NRF9151_XXCA");
    EXPECT_EQ(hwio::device::findPart(*lte, 0x9160)->jlinkDevice, "NRF9160_xxAA");
    EXPECT_EQ(hwio::device::pibRange(*app).start, 0x10001080U);
    EXPECT_EQ(hwio::device::pibRange(*lte).start, 0x00FF8108U);
    EXPECT_EQ(hwio::device::pibRange(*lte).size(), 128U);
    EXPECT_EQ(app->defaultErase, hwio::device::EraseScope::Code);
    EXPECT_EQ(lte->defaultErase, hwio::device::EraseScope::All);
    EXPECT_EQ(lte->recoverImage, hwio::device::RecoverImage::Nrf91DisableApProtect);
    EXPECT_EQ(app->chipFamily.ctrlApIndex, 1U);
    EXPECT_EQ(lte->chipFamily.ctrlApIndex, 4U);
    EXPECT_TRUE(app->pibErasableWithUicr);
    EXPECT_FALSE(lte->pibErasableWithUicr);
}

TEST(Profiles, FlashLayoutIsConsistent) {
    for (const hwio::device::DeviceProfile* profile : ProfileRegistry::all()) {
        for (const hwio::device::TargetProfile& target : profile->targets) {
            if (!target.supported) {
                continue; // plan 0057: no parts and no memory
            }
            EXPECT_FALSE(target.parts.empty()) << target.id;
            EXPECT_EQ(target.parts.front().jlinkDevice, target.jlinkDevice) << target.id;
            EXPECT_FALSE(target.flash.empty()) << target.id;
            EXPECT_FALSE(target.uicr.overlaps(target.flash)) << target.id;
            if (target.vendor == hwio::device::ChipVendor::Nordic) {
                EXPECT_TRUE(target.uicr.contains(hwio::device::pibRange(target))) << target.id;
            }
        }
    }
}

// Plan 0039 A1 (ADR-0274): the profile invariants of the two vendors.
TEST(Profiles, VendorInvariants) {
    for (const hwio::device::DeviceProfile* profile : ProfileRegistry::all()) {
        for (const hwio::device::TargetProfile& target : profile->targets) {
            if (target.vendor == hwio::device::ChipVendor::Nordic) {
                EXPECT_FALSE(target.stm32.has_value()) << target.id;
                EXPECT_FALSE(target.dataEeprom.has_value()) << target.id;
                EXPECT_FALSE(target.chipFamily.name.empty()) << target.id;
                for (const hwio::device::ChipPart& part : target.parts) {
                    EXPECT_FALSE(part.stm32.has_value()) << target.id;
                    EXPECT_NE(part.part, 0U) << target.id;
                }
                if (target.supported) {
                    // Plan 0057: a shipped Nordic family is identified by FICR and recovered
                    // through the CTRL-AP (step 1).
                    EXPECT_EQ(target.chipFamily.identification,
                              hwio::jlink::ChipIdentification::FicrPart)
                        << target.id;
                    EXPECT_EQ(target.chipFamily.recoverKind,
                              hwio::jlink::RecoverKind::CtrlApEraseAll)
                        << target.id;
                    EXPECT_NE(target.chipFamily.ficrPart, 0U) << target.id;
                }
                continue;
            }
            EXPECT_TRUE(target.supported) << target.id;
            // STM32: no UICR / PIB / CTRL-AP data, one part with its STM32 id, mass erase.
            ASSERT_TRUE(target.stm32.has_value()) << target.id;
            EXPECT_TRUE(target.chipFamily.name.empty()) << target.id;
            EXPECT_EQ(target.chipFamily.ficrPart, 0U) << target.id;
            EXPECT_EQ(target.chipFamily.ctrlApIndex, 0U) << target.id;
            EXPECT_TRUE(target.uicr.empty()) << target.id;
            EXPECT_EQ(target.pibOffset, 0U) << target.id;
            EXPECT_EQ(target.recoverImage, hwio::device::RecoverImage::None) << target.id;
            EXPECT_EQ(target.defaultErase, hwio::device::EraseScope::All) << target.id;
            EXPECT_TRUE(target.rttTerminal.empty()) << target.id;
            ASSERT_EQ(target.parts.size(), 1U) << target.id;
            const hwio::device::ChipPart& part = target.parts.front();
            ASSERT_TRUE(part.stm32.has_value()) << target.id;
            EXPECT_EQ(part.part, 0U) << target.id;
            EXPECT_EQ(hwio::device::findStm32PartById(part.id), &part) << target.id;
            // The flash, EEPROM and RAM do not overlap; memory writes never reach the flash
            // interface (ADR-0160).
            EXPECT_EQ(target.flash.start, 0x08000000U) << target.id;
            EXPECT_EQ(target.flash.size(), std::uint64_t{part.stm32->flashSizeKib} * 1024)
                << target.id;
            if (target.dataEeprom) {
                EXPECT_FALSE(target.dataEeprom->overlaps(target.flash)) << target.id;
                EXPECT_TRUE(target.stm32->dataEepromArea.contains(*target.dataEeprom)) << target.id;
            }
            EXPECT_FALSE(target.ram.overlaps(target.flash)) << target.id;
            const hwio::firmware::AddressRange flashInterface{
                .start = target.stm32->flashInterface, .end = target.stm32->flashInterface + 4};
            EXPECT_TRUE(std::ranges::any_of(target.writeDenied,
                                            [&](const hwio::firmware::AddressRange& range) {
                                                return range.contains(flashInterface);
                                            }))
                << target.id;
        }
    }
}

} // namespace

namespace {

// M6 (plan/features/0013, ADR-0099): RAM and peripheral ranges (half-open), no RTT prompt yet
// (open question 25).
TEST(Profiles, ChesterMemoryRangesAndPrompt) {
    const auto& chester = *ProfileRegistry::find("chester");
    for (const std::string_view id : {std::string_view("app"), std::string_view("lte")}) {
        const auto* target = hwio::device::findTarget(chester, id);
        ASSERT_NE(target, nullptr);
        EXPECT_EQ(target->ram,
                  (hwio::firmware::AddressRange{.start = 0x20000000, .end = 0x20040000}))
            << id;
        ASSERT_EQ(target->peripherals.size(), 2U) << id;
        EXPECT_EQ(target->peripherals[0],
                  (hwio::firmware::AddressRange{.start = 0x40000000, .end = 0x60000000}));
        EXPECT_EQ(target->peripherals[1],
                  (hwio::firmware::AddressRange{.start = 0xE0000000, .end = 0xE0100000}));
        EXPECT_TRUE(target->shellPrompt.empty()) << id;
        EXPECT_FALSE(target->ram.overlaps(target->flash)) << id;
        EXPECT_FALSE(target->ram.overlaps(target->uicr)) << id;
    }
}

// ADR-0160: the flash controller (NVMC) block of each target is denied to memory writes; on the
// nRF91 both the secure and the non-secure alias. ADR-0164: also the FPB and the System Control
// Space on both targets.
TEST(Profiles, ChesterWriteDeniedRanges) {
    constexpr hwio::firmware::AddressRange fpb{.start = 0xE0002000, .end = 0xE0003000};
    constexpr hwio::firmware::AddressRange scs{.start = 0xE000E000, .end = 0xE000F000};
    const auto& chester = *ProfileRegistry::find("chester");
    const auto* app = hwio::device::findTarget(chester, "app");
    ASSERT_NE(app, nullptr);
    ASSERT_EQ(app->writeDenied.size(), 3U);
    EXPECT_EQ(app->writeDenied[0],
              (hwio::firmware::AddressRange{.start = 0x4001E000, .end = 0x4001F000}));
    EXPECT_EQ(app->writeDenied[1], fpb);
    EXPECT_EQ(app->writeDenied[2], scs);
    const auto* lte = hwio::device::findTarget(chester, "lte");
    ASSERT_NE(lte, nullptr);
    ASSERT_EQ(lte->writeDenied.size(), 4U);
    EXPECT_EQ(lte->writeDenied[0],
              (hwio::firmware::AddressRange{.start = 0x40039000, .end = 0x4003A000}));
    EXPECT_EQ(lte->writeDenied[1],
              (hwio::firmware::AddressRange{.start = 0x50039000, .end = 0x5003A000}));
    EXPECT_EQ(lte->writeDenied[2], fpb);
    EXPECT_EQ(lte->writeDenied[3], scs);
}

// The error code of checkMemoryWrite(); nullopt = allowed.
std::optional<hwio::ErrorCode> writeCode(std::string_view targetId, std::uint32_t address,
                                         std::size_t size) {
    const auto* target = hwio::device::findTarget(*ProfileRegistry::find("chester"), targetId);
    const hwio::Status status = hwio::device::checkMemoryWrite(*target, address, size);
    if (status) {
        return std::nullopt;
    }
    return status.error().code;
}

constexpr std::optional<hwio::ErrorCode> denied{hwio::ErrorCode::TargetAddressOutOfRange};

// ADR-0160: the NVMC task registers (nRF52840: CONFIG 0x504, ERASEPAGE 0x508, ERASEALL 0x50C,
// ERASEUICR 0x514; nRF9160: CONFIG 0x504, ERASEALL 0x50C, ERASEPAGEPARTIALCFG 0x51C, register
// offsets from the product specifications, to confirm) and every partial overlap are rejected.
TEST(Profiles, NvmcWritesAreDenied) {
    for (const std::uint32_t offset : {0x504U, 0x508U, 0x50CU, 0x514U}) {
        EXPECT_EQ(writeCode("app", 0x4001E000U + offset, 4), denied) << offset;
    }
    for (const std::uint32_t base : {0x40039000U, 0x50039000U}) {
        for (const std::uint32_t offset : {0x504U, 0x50CU, 0x51CU}) {
            EXPECT_EQ(writeCode("lte", base + offset, 4), denied) << base + offset;
        }
        EXPECT_EQ(writeCode("lte", base - 4, 8), denied) << base;            // over the start
        EXPECT_EQ(writeCode("lte", base + 0xFFC, 8), denied) << base;        // over the end
        EXPECT_EQ(writeCode("lte", base - 0x1000, 0x3000), denied) << base;  // around it
        EXPECT_EQ(writeCode("lte", base - 4, 4), std::nullopt) << base;      // adjacent below
        EXPECT_EQ(writeCode("lte", base + 0x1000, 4), std::nullopt) << base; // adjacent above
    }
    EXPECT_EQ(writeCode("app", 0x4001DFFC, 8), denied);
    EXPECT_EQ(writeCode("app", 0x4001EFFC, 8), denied);
    EXPECT_EQ(writeCode("app", 0x4001DFFC, 4), std::nullopt);
    EXPECT_EQ(writeCode("app", 0x4001F000, 4), std::nullopt);
    // The app target denies only its own NVMC (0x40039000 is another peripheral on nRF52840).
    EXPECT_EQ(writeCode("app", 0x4003950C, 4), std::nullopt);

    const auto* app = hwio::device::findTarget(*ProfileRegistry::find("chester"), "app");
    const hwio::Status status = hwio::device::checkMemoryWrite(*app, 0x4001E50C, 4);
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().detail,
              "requested 0x4001E50C-0x4001E510; denied 0x4001E000-0x4001F000");
}

// ADR-0164: the registers through which a write could make the CPU run code are denied on both
// targets: SCB->VTOR, NVIC STIR, DCRSR (System Control Space) and the FPB (FP_CTRL, a comparator);
// the neighbouring DWT and the address right after the FPB stay writable.
TEST(Profiles, CodeExecutionRegistersAreDenied) {
    for (const std::string_view target : {"app", "lte"}) {
        EXPECT_EQ(writeCode(target, 0xE000ED08, 4), denied) << target;       // SCB->VTOR
        EXPECT_EQ(writeCode(target, 0xE000EF00, 4), denied) << target;       // NVIC STIR
        EXPECT_EQ(writeCode(target, 0xE000EDF4, 4), denied) << target;       // DCRSR
        EXPECT_EQ(writeCode(target, 0xE000E100, 4), denied) << target;       // NVIC ISER0
        EXPECT_EQ(writeCode(target, 0xE0002000, 4), denied) << target;       // FP_CTRL
        EXPECT_EQ(writeCode(target, 0xE0002008, 4), denied) << target;       // FP_COMP0
        EXPECT_EQ(writeCode(target, 0xE0001FFC, 8), denied) << target;       // over the FPB start
        EXPECT_EQ(writeCode(target, 0xE000EFFC, 8), denied) << target;       // over the SCS end
        EXPECT_EQ(writeCode(target, 0xE0001000, 4), std::nullopt) << target; // DWT_CTRL
        EXPECT_EQ(writeCode(target, 0xE0001FFC, 4), std::nullopt) << target; // below the FPB
        EXPECT_EQ(writeCode(target, 0xE0003000, 4), std::nullopt) << target; // after the FPB
        EXPECT_EQ(writeCode(target, 0xE000DFFC, 4), std::nullopt) << target; // below the SCS
        EXPECT_EQ(writeCode(target, 0xE000F000, 4), std::nullopt) << target; // after the SCS
    }
    const auto* app = hwio::device::findTarget(*ProfileRegistry::find("chester"), "app");
    const hwio::Status status = hwio::device::checkMemoryWrite(*app, 0xE000ED08, 4);
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().detail,
              "requested 0xE000ED08-0xE000ED0C; denied 0xE000E000-0xE000F000");
    EXPECT_FALSE(status.error().cause.empty());
}

// The flash rules of planImage (ADR-0035, ADR-0036) as one public helper (review: CLI, MCP).
TEST(Profiles, CheckFlashWrite) {
    const auto& chester = *ProfileRegistry::find("chester");
    const auto code = [&](std::string_view targetId, std::uint32_t address, std::size_t size,
                          bool allowUicr) -> std::optional<hwio::ErrorCode> {
        const hwio::Status status = hwio::device::checkFlashWrite(
            *hwio::device::findTarget(chester, targetId), address, size, allowUicr);
        return status ? std::nullopt : std::optional(status.error().code);
    };
    using hwio::ErrorCode;
    EXPECT_EQ(code("app", 0x00010000, 8, false), std::nullopt);
    EXPECT_EQ(code("app", 0x000FFFF8, 8, false), std::nullopt); // ends at flash end
    EXPECT_EQ(code("app", 0x000FFFF8, 16, false), ErrorCode::FirmwareOutOfRange); // past it
    EXPECT_EQ(code("app", 0x20000000, 4, true), ErrorCode::FirmwareOutOfRange);   // RAM
    EXPECT_EQ(code("app", 0x10001000, 4, false), ErrorCode::FirmwareUicrInImage);
    EXPECT_EQ(code("app", 0x10001000, 4, true), std::nullopt);
    EXPECT_EQ(code("app", 0x10001080, 1, true), ErrorCode::FirmwareOutOfRange); // the PIB
    EXPECT_EQ(code("app", 0x1000107C, 8, true), ErrorCode::FirmwareOutOfRange); // into the PIB
    EXPECT_EQ(code("app", 0x10001100, 4, true), std::nullopt);                  // after it
    EXPECT_EQ(code("lte", 0x00FF8108, 4, true), ErrorCode::FirmwareOutOfRange); // lte PIB
    EXPECT_EQ(code("lte", 0x00FF8000, 4, false), ErrorCode::FirmwareUicrInImage);
    // Range errors win over the UICR rule.
    EXPECT_EQ(code("app", 0x10001080, 4, false), ErrorCode::FirmwareOutOfRange);
}

// ADR-0160: reads may touch any range that does not wrap past 0xFFFFFFFF.
TEST(Profiles, MemoryReadsAreUnrestrictedButMustNotWrap) {
    EXPECT_TRUE(hwio::device::checkMemoryRead(0x10000100, 4));  // FICR
    EXPECT_TRUE(hwio::device::checkMemoryRead(0xE00FF000, 64)); // ROM table
    EXPECT_TRUE(hwio::device::checkMemoryRead(0x30000000, 4));  // unmapped: the backend fails
    EXPECT_TRUE(hwio::device::checkMemoryRead(0xFFFFFFFC, 4));  // ends exactly at 2^32
    const hwio::Status wrapped = hwio::device::checkMemoryRead(0xFFFFFFFC, 8);
    ASSERT_FALSE(wrapped);
    EXPECT_EQ(wrapped.error().code, hwio::ErrorCode::TargetAddressOutOfRange);
}

} // namespace

// ---- plan 0021 (ADR-0165, ADR-0167) ---------------------------------------------------------

namespace {

TEST(Profiles, ChesterLteDesignatedFirmware) {
    const auto& chester = *ProfileRegistry::find("chester");
    const auto* lte = hwio::device::findTarget(chester, "lte");
    ASSERT_NE(lte, nullptr);
    ASSERT_TRUE(lte->designatedFirmware.has_value());
    const hwio::firmware::DesignatedFirmware designated =
        lte->designatedFirmware.value_or(hwio::firmware::DesignatedFirmware{});
    EXPECT_EQ(designated.name, "HARDWARIO LTE firmware");
    EXPECT_EQ(designated.version, "1.7.0");
    EXPECT_EQ(designated.url, "https://docs.hardwario.com/download/hio-chester-lte-v1.7.0.zip");
    EXPECT_EQ(hwio::firmware::toHex(designated.sha256),
              "95d301a11738bcd9a9df4726159361d64fd8f681c3546f479d46b49f4bf0fe49");
    EXPECT_EQ(designated.kind, hwio::firmware::FirmwareKind::LteBundle);
    // The application MCU has no designated firmware (it is chosen from the catalog).
    EXPECT_FALSE(hwio::device::findTarget(chester, "app")->designatedFirmware.has_value());
}

TEST(Profiles, EveryDesignatedFirmwareIsHttps) {
    for (const hwio::device::DeviceProfile* profile : ProfileRegistry::all()) {
        for (const hwio::device::TargetProfile& target : profile->targets) {
            if (target.designatedFirmware) {
                EXPECT_TRUE(target.designatedFirmware->url.starts_with("https://")) << target.id;
                EXPECT_FALSE(target.designatedFirmware->name.empty()) << target.id;
                EXPECT_FALSE(target.designatedFirmware->version.empty()) << target.id;
                const std::string_view tag = target.designatedFirmware->cacheTag;
                EXPECT_TRUE(!tag.empty() && tag.size() <= 8 && std::ranges::all_of(tag, [](char c) {
                    return c >= 'a' && c <= 'z';
                })) << target.id;
            }
        }
    }
}

// Plan 0040 A1 (ADR-0278): the prepared LoRaWAN module firmware, lora-modem 1.4.1 for CHESTER.
TEST(Profiles, ChesterLrwDesignatedFirmware) {
    const auto& chester = *ProfileRegistry::find("chester");
    const auto* lrw = hwio::device::findTarget(chester, "lrw");
    ASSERT_NE(lrw, nullptr);
    const auto designated = hwio::device::designatedFirmwareOf(*lrw);
    ASSERT_TRUE(designated.has_value());
    const hwio::firmware::DesignatedFirmware entry =
        designated.value_or(hwio::firmware::DesignatedFirmware{});
    EXPECT_EQ(entry.name, "lora-modem for CHESTER");
    EXPECT_EQ(entry.version, "1.4.1");
    EXPECT_EQ(entry.url, "https://github.com/hardwario/lora-modem/releases/download/v1.4.1/"
                         "lora-modem-1.4.1.chester.hex");
    EXPECT_EQ(hwio::firmware::toHex(entry.sha256),
              "e9215b222b68092c33d9a31330bdec6ebea1afaf1cd1844f74cd8745c46ff2e6");
    EXPECT_EQ(entry.kind, hwio::firmware::FirmwareKind::AppHex);
    EXPECT_EQ(entry.cacheTag, "lrw");
    EXPECT_EQ(lrw->designatedFirmware.value_or(hwio::firmware::DesignatedFirmware{}).cacheTag,
              "lrw");
    // The shared part has none: the generic STM32 chip of the same part offers no firmware.
    EXPECT_FALSE(lrw->parts.front().designatedFirmware.has_value());
    const auto* generic =
        hwio::device::findTarget(*ProfileRegistry::find("stm32"), "stm32l0-cat5-192k");
    ASSERT_NE(generic, nullptr);
    EXPECT_FALSE(hwio::device::designatedFirmwareOf(*generic).has_value());
    EXPECT_EQ(hwio::device::findTarget(chester, "lte")
                  ->designatedFirmware.value_or(hwio::firmware::DesignatedFirmware{})
                  .cacheTag,
              "lte");
}

// Plan 0040 A2 (ADR-0274, ADR-0352): the LoRaWAN module target of CHESTER.
TEST(Profiles, ChesterLrwTarget) {
    const auto& chester = *ProfileRegistry::find("chester");
    ASSERT_EQ(chester.targets.size(), 3U);
    const auto* lrw = hwio::device::findTarget(chester, "lrw");
    ASSERT_NE(lrw, nullptr);
    EXPECT_EQ(hwio::device::targetDisplayName(*lrw), QStringLiteral("LoRaWAN module"));
    EXPECT_EQ(lrw->vendor, hwio::device::ChipVendor::Stm32);
    EXPECT_EQ(lrw->jlinkDevice, "STM32L072CZ");
    ASSERT_EQ(lrw->parts.size(), 1U);
    // The part is the shared curated entry (described once).
    EXPECT_EQ(&lrw->parts.front(), hwio::device::findStm32PartById("stm32l0-cat5-192k"));
    EXPECT_TRUE(lrw->rttTerminal.empty());
    EXPECT_EQ(lrw->defaultErase, hwio::device::EraseScope::All);
    EXPECT_EQ(lrw->flash, (hwio::firmware::AddressRange{.start = 0x08000000, .end = 0x08030000}));
    EXPECT_EQ(lrw->ram, (hwio::firmware::AddressRange{.start = 0x20000000, .end = 0x20005000}));
    ASSERT_EQ(lrw->connectionGuide.size(), 1U);
    EXPECT_EQ(lrw->connectionGuide.front().illustrationSlot, "chester-lrw-cable");
    EXPECT_EQ(
        hwio::device::guideStepBody(lrw->connectionGuide.front()),
        QStringLiteral("Connect the J-Link to the programming connector of the LoRaWAN module. "
                       "The red wire goes on the side of the white dot."));
    // The memory-write ranges are those of the generic STM32L0 target.
    const auto* generic =
        hwio::device::findTarget(*ProfileRegistry::find("stm32"), "stm32l0-cat5-192k");
    ASSERT_NE(generic, nullptr);
    EXPECT_TRUE(std::ranges::equal(lrw->peripherals, generic->peripherals));
    EXPECT_TRUE(std::ranges::equal(lrw->writeDenied, generic->writeDenied));
    EXPECT_FALSE(hwio::device::checkMemoryWrite(*lrw, 0x40022004, 4));
    EXPECT_TRUE(hwio::device::checkMemoryWrite(*lrw, 0x20000000, 4));
    // The console target stays `app` (ADR-0233).
    EXPECT_TRUE(hwio::device::hasConsole(chester));
    ASSERT_TRUE(chester.ble.has_value());
    EXPECT_EQ(chester.ble.value_or(hwio::device::BleProfile{}).consoleTargetId, "app");
}

TEST(Profiles, ChesterFirmwareDocsUrlPerLanguage) {
    const auto& chester = *ProfileRegistry::find("chester");
    ASSERT_EQ(chester.firmwareDocsUrl.size(), 2U);
    EXPECT_EQ(chester.firmwareDocsUrl.front().language, "en"); // the fallback comes first
    const std::string_view english =
        "https://docs.hardwario.com/chester/catalog-applications/catalog-applications/"
        "#application-firmware";
    const std::string_view czech =
        "https://docs.hardwario.com/cs/chester/catalog-applications/catalog-applications/"
        "#application-firmware";
    EXPECT_EQ(hwio::device::firmwareDocsUrlFor(chester, "en"), english);
    EXPECT_EQ(hwio::device::firmwareDocsUrlFor(chester, "cs"), czech);
    EXPECT_EQ(hwio::device::firmwareDocsUrlFor(chester, "cs_CZ"), czech);
    EXPECT_EQ(hwio::device::firmwareDocsUrlFor(chester, "cs-CZ"), czech);
    EXPECT_EQ(hwio::device::firmwareDocsUrlFor(chester, "de"), english);
    EXPECT_EQ(hwio::device::firmwareDocsUrlFor(chester, ""), english);
    // The catalog URL stays the download base (ADR-0037).
    EXPECT_EQ(chester.firmwareCatalogUrl, "https://firmware.hardwario.com/chester");
}

using hwio::device::aliasHint;
using hwio::device::CommandAlias;

// Plan 0073 C3 (ADR-0486): CHESTER's aliases for restarting the device.
TEST(Profiles, ChesterCommandAliases) {
    const auto& chester = *ProfileRegistry::find("chester");
    ASSERT_EQ(chester.commandAliases.size(), 3U);
    for (const std::string_view typed : {"reboot", "restart", "reset"}) {
        const auto alias = std::ranges::find(chester.commandAliases, typed, &CommandAlias::typed);
        ASSERT_NE(alias, chester.commandAliases.end()) << typed;
        EXPECT_EQ(alias->use, "kernel reboot cold");
    }
    // Other profiles have none.
    for (const auto* profile : ProfileRegistry::all()) {
        if (profile->id != "chester") {
            EXPECT_TRUE(profile->commandAliases.empty()) << profile->id;
        }
    }
    EXPECT_TRUE(hwio::device::genericConsoleProfile().commandAliases.empty());
}

TEST(Profiles, AliasHintMatchesCommandNotFoundOfAnAlias) {
    constexpr std::array aliases{CommandAlias{.typed = "reboot", .use = "kernel reboot cold"},
                                 CommandAlias{.typed = "reset", .use = "kernel reboot cold"}};
    const auto hint = aliasHint("reboot", "reboot: command not found", aliases);
    ASSERT_TRUE(hint.has_value());
    const CommandAlias alias = hint.value_or(CommandAlias{});
    EXPECT_EQ(alias.typed, "reboot");
    EXPECT_EQ(alias.use, "kernel reboot cold");
    // The first word counts; spaces and tabs around the reply and ANSI colours are ignored.
    EXPECT_TRUE(aliasHint("  reset now", "reset: command not found", aliases).has_value());
    EXPECT_TRUE(
        aliasHint("reboot", "\x1b[1;31mreboot: command not found\x1b[0m  ", aliases).has_value());
    EXPECT_TRUE(aliasHint("reboot\t", "\treboot: command not found", aliases).has_value());
}

TEST(Profiles, AliasHintIgnoresOtherCommandsAndReplies) {
    constexpr std::array aliases{CommandAlias{.typed = "reboot", .use = "kernel reboot cold"}};
    // Not an alias: no hint, whatever the device answers.
    EXPECT_FALSE(aliasHint("foo", "foo: command not found", aliases).has_value());
    // An alias the device knows: no hint.
    EXPECT_FALSE(aliasHint("reboot", "Rebooting...", aliases).has_value());
    // The reply names another command, or is only similar.
    EXPECT_FALSE(aliasHint("reboot", "restart: command not found", aliases).has_value());
    EXPECT_FALSE(aliasHint("reboot", "reboot: command not found!", aliases).has_value());
    EXPECT_FALSE(aliasHint("reboot", "xreboot: command not found", aliases).has_value());
    EXPECT_FALSE(aliasHint("reboot", "", aliases).has_value());
    // Case-sensitive, like the device's shell.
    EXPECT_FALSE(aliasHint("Reboot", "Reboot: command not found", aliases).has_value());
    // Nothing typed, no aliases.
    EXPECT_FALSE(aliasHint("", ": command not found", aliases).has_value());
    EXPECT_FALSE(aliasHint("reboot", "reboot: command not found", {}).has_value());
}

} // namespace
