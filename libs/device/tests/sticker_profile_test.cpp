// Plan 0058 A3 / A4 / A5 / A7 / A8 (ADR-0405 ... ADR-0408, ADR-0416, ADR-0452 ... ADR-0454): the
// STICKER J-Link target `app` and the STM32WL family as profile data - the target's ranges and
// flags, the generic STM32WL part, the profile invariants of preserved targets and of the STM32WL
// family, the flash-write rule of the preserved `storage` range, the gated unlock, the prepared
// firmware entries (the GitHub-published SHA-256 of F16; the download check is still open) and the
// ADR-0416 secret lists (refusedFromRemote, ConsoleRedaction of the console file and the history).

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
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <ios>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

using hwio::ErrorCode;
using hwio::device::ChipVendor;
using hwio::device::ConsoleLine;
using hwio::device::ConsoleRedaction;
using hwio::device::Direction;
using hwio::device::EraseScope;
using hwio::device::ProfileRegistry;
using hwio::device::TargetProfile;
using hwio::firmware::AddressRange;

const TargetProfile& stickerApp() {
    return *hwio::device::findTarget(*ProfileRegistry::find("sticker"), "app");
}

const TargetProfile& stm32Chip(std::string_view id) {
    return *hwio::device::findTarget(*ProfileRegistry::find("stm32"), id);
}

TEST(StickerProfile, AppTargetIsTheStm32wle5WithItsStorageKept) {
    const TargetProfile& app = stickerApp();
    EXPECT_EQ(app.vendor, ChipVendor::Stm32);
    EXPECT_EQ(app.jlinkDevice, "STM32WLE5CC");
    ASSERT_EQ(app.parts.size(), 1U);
    EXPECT_EQ(app.parts.front().id, "stm32wle5-256k");
    ASSERT_TRUE(app.stm32.has_value());
    const hwio::jlink::Stm32Protection wl = app.stm32.value_or(hwio::jlink::Stm32Protection{});
    EXPECT_EQ(wl.family, "STM32WL");
    EXPECT_FALSE(wl.unlockVerified); // ADR-0454
    // F5: code + history writable, storage preserved.
    EXPECT_EQ(app.flash, (AddressRange{.start = 0x08000000, .end = 0x0803C000}));
    ASSERT_EQ(app.preserved.size(), 1U);
    EXPECT_EQ(app.preserved.front(), (AddressRange{.start = 0x0803C000, .end = 0x08040000}));
    EXPECT_EQ(app.defaultErase, EraseScope::Code);
    EXPECT_EQ(app.ram, (AddressRange{.start = 0x20000000, .end = 0x20010000}));
    EXPECT_FALSE(app.dataEeprom.has_value());
    // ADR-0410 (unverified until P0.3 / P0.10), ADR-0452, ADR-0405 (unverified until P0.6).
    EXPECT_EQ(app.connectUnderReset, hwio::device::ConnectUnderReset::Fallback);
    EXPECT_EQ(app.wakeRetry, std::chrono::seconds(60));
    EXPECT_TRUE(app.refuseFullEraseOverMcp);
    EXPECT_EQ(app.rttTerminal, "Terminal");
    EXPECT_EQ(app.rttLogger, "Logger");
    EXPECT_TRUE(app.shellPrompt.empty());
    EXPECT_FALSE(app.defaultSpeedKhz.has_value()); // P0.8: automatic
    ASSERT_EQ(app.connectionGuide.size(), 1U);
    EXPECT_EQ(app.connectionGuide.front().illustrationSlot, "sticker-swd-cable");
    EXPECT_EQ(hwio::device::targetDisplayNameText(app).english, QStringLiteral("STICKER"));
}

// F19-F23 (unverified until Phase 0 P0.1 / P0.4).
TEST(StickerProfile, Stm32wlFamilyData) {
    const hwio::jlink::Stm32Protection wl =
        stickerApp().stm32.value_or(hwio::jlink::Stm32Protection{});
    EXPECT_EQ(wl.method, hwio::jlink::Stm32OptionMethod::OptrRegister);
    EXPECT_EQ(wl.idcodeAddress, 0xE0042000U);
    EXPECT_EQ(wl.flashSizeAddress, 0x1FFF75E0U);
    EXPECT_EQ(wl.flashInterface, 0x58004000U);
    EXPECT_EQ(wl.flashInterface + wl.optrOffset, 0x58004020U);
    EXPECT_EQ(wl.flashInterface + wl.pecrOffset, 0x58004014U);
    EXPECT_EQ(wl.peKeys[0], 0x45670123U);
    EXPECT_EQ(wl.peKeys[1], 0xCDEF89ABU);
    EXPECT_EQ(wl.optKeys[0], 0x08192A3BU);
    EXPECT_EQ(wl.optKeys[1], 0x4C5D6E7FU);
    EXPECT_EQ(wl.optStartMask, 1U << 17U);
    EXPECT_EQ(wl.oblLaunchMask, 1U << 27U);
    EXPECT_EQ(wl.erasedValue, 0xFF);
    EXPECT_EQ(wl.optionBytes, 0U);
    EXPECT_TRUE(wl.dataEepromArea.empty());
    // The STM32L0 family keeps its values and its verified unlock (plan 0039).
    const hwio::jlink::Stm32Protection l0 =
        stm32Chip("stm32l0-cat3-64k").stm32.value_or(hwio::jlink::Stm32Protection{});
    EXPECT_EQ(l0.method, hwio::jlink::Stm32OptionMethod::OptionWord);
    EXPECT_TRUE(l0.unlockVerified);
    EXPECT_EQ(l0.erasedValue, 0x00);
}

// ADR-0406 (D4 fallback, D5): only the 256 KiB part, generic texts, no storage protection.
TEST(StickerProfile, GenericStm32wlPart) {
    const hwio::device::ChipPart* part = hwio::device::findStm32PartById("stm32wle5-256k");
    ASSERT_NE(part, nullptr);
    ASSERT_TRUE(part->stm32.has_value());
    EXPECT_EQ(part->stm32.value_or(hwio::device::Stm32Id{}).devId, 0x497);
    EXPECT_EQ(part->stm32.value_or(hwio::device::Stm32Id{}).flashSizeKib, 256);
    EXPECT_EQ(part->jlinkDevice, "STM32WLE5CC");
    EXPECT_NE(std::string_view(part->hintSourceText).find("connect it as STICKER"),
              std::string_view::npos);
    EXPECT_EQ(hwio::device::findStm32PartById("stm32wle5-64k"), nullptr);
    EXPECT_EQ(hwio::device::findStm32PartById("stm32wle5-128k"), nullptr);
    EXPECT_EQ(hwio::device::findStm32PartByChip(0x497, 256), part);
    const TargetProfile& chip = stm32Chip("stm32wle5-256k");
    EXPECT_TRUE(chip.preserved.empty());
    EXPECT_EQ(chip.defaultErase, EraseScope::All);
    EXPECT_EQ(chip.flash, (AddressRange{.start = 0x08000000, .end = 0x08040000}));
    EXPECT_TRUE(chip.refuseFullEraseOverMcp); // ADR-0452
    EXPECT_TRUE(chip.rttTerminal.empty());
    EXPECT_FALSE(hwio::device::designatedFirmwareOf(chip).has_value());
}

// Full erases refused over MCP, and the preserved ranges unreadable over MCP (ADR-0458).
void expectMcpGuards(const hwio::device::DeviceProfile& deviceProfile, const TargetProfile& target,
                     bool wl) {
    if (wl || !target.preserved.empty()) {
        EXPECT_TRUE(target.refuseFullEraseOverMcp) << deviceProfile.id << ":" << target.id;
    }
    if (target.stm32 && !target.stm32->unlockVerified) {
        EXPECT_TRUE(target.refuseFullEraseOverMcp) << deviceProfile.id << ":" << target.id;
    }
    // ADR-0458: MCP never reads the preserved ranges, nor the last 16 KiB of an STM32WL
    // part (a STICKER's `storage`), also through the boot alias at 0x00000000.
    for (const AddressRange& range : target.preserved) {
        EXPECT_TRUE(std::ranges::any_of(target.mcpUnreadable, [&](const AddressRange& unreadable) {
            return unreadable.contains(range);
        })) << target.id;
    }
}

// The last 16 KiB of an STM32WL part (a STICKER's `storage`) are never read over MCP, also
// through the boot alias at 0x00000000 (ADR-0458).
void expectStorageTailUnreadable(const TargetProfile& target) {
    const std::uint64_t end =
        target.preserved.empty() ? target.flash.end : target.preserved.back().end;
    for (const AddressRange& tail :
         {AddressRange{.start = end - 0x4000, .end = end},
          AddressRange{.start = end - 0x08000000 - 0x4000, .end = end - 0x08000000}}) {
        EXPECT_TRUE(
            hwio::device::mcpUnreadableOverlap(target, static_cast<std::uint32_t>(tail.start), 1)
                .has_value())
            << target.id;
        EXPECT_TRUE(
            hwio::device::mcpUnreadableOverlap(target, static_cast<std::uint32_t>(tail.end - 1), 1)
                .has_value())
            << target.id;
        EXPECT_FALSE(hwio::device::mcpUnreadableOverlap(
                         target, static_cast<std::uint32_t>(tail.start - 4), 4)
                         .has_value())
            << target.id;
    }
}

// A target with preserved ranges (plan 0058).
void expectPreservedTarget(const TargetProfile& target) {
    EXPECT_EQ(target.defaultErase, EraseScope::Code) << target.id;
    EXPECT_TRUE(hwio::device::destroysIdentity(target)) << target.id;
    EXPECT_FALSE(hwio::device::erasesWholeChip(target, EraseScope::Code)) << target.id;
    EXPECT_TRUE(hwio::device::erasesWholeChip(target, EraseScope::All)) << target.id;
    EXPECT_GT(target.wakeRetry.count(), 0) << target.id;
    for (const AddressRange& range : target.preserved) {
        EXPECT_FALSE(range.overlaps(target.flash)) << target.id;
        EXPECT_FALSE(range.overlaps(target.ram)) << target.id;
    }
    // The firmware-only erase is bounded (plan 0058 Bounds: 240 KiB) and needs 0xFF.
    EXPECT_LE(target.flash.size(), 240U * 1024U) << target.id;
    ASSERT_TRUE(target.stm32.has_value());
    EXPECT_EQ(target.stm32.value_or(hwio::jlink::Stm32Protection{}).erasedValue, 0xFF);
}

// Plan 0058 "Tests added (2026-12-01)": every STM32WL target and every target with preserved
// ranges refuses a full erase over MCP; a preserved target erases only its writable range by
// default, its ranges do not overlap the flash, and its full erase / unlock destroy the identity.
TEST(StickerProfile, Invariants) {
    for (const hwio::device::DeviceProfile* profile : ProfileRegistry::all()) {
        for (const TargetProfile& target : profile->targets) {
            const bool wl = target.stm32 &&
                            target.stm32->method == hwio::jlink::Stm32OptionMethod::OptrRegister;
            expectMcpGuards(*profile, target, wl);
            if (wl && target.flash.start == 0x08000000) {
                expectStorageTailUnreadable(target);
            }
            if (!wl && target.preserved.empty()) {
                EXPECT_TRUE(target.mcpUnreadable.empty()) << profile->id << ":" << target.id;
            }
            if (target.preserved.empty()) {
                EXPECT_FALSE(hwio::device::destroysIdentity(target)) << target.id;
                continue;
            }
            expectPreservedTarget(target);
        }
    }
    // STM32L0 erases stay whole-chip erases (plan 0039).
    EXPECT_TRUE(hwio::device::erasesWholeChip(stm32Chip("stm32l0-cat3-64k"), EraseScope::Code));
    EXPECT_FALSE(stm32Chip("stm32l0-cat3-64k").refuseFullEraseOverMcp);
    EXPECT_TRUE(hwio::device::erasesWholeChip(stm32Chip("stm32wle5-256k"), EraseScope::Code));
}

// ADR-0407 (D9): an image with records in `storage` is refused, with no override.
TEST(StickerProfile, FlashWritesNeverReachTheStorage) {
    const TargetProfile& app = stickerApp();
    EXPECT_TRUE(hwio::device::checkFlashWrite(app, 0x08000000, 0x34000, false));
    EXPECT_TRUE(hwio::device::checkFlashWrite(app, 0x08000000, 0x3C000, false));
    for (const auto& [address, size] : {std::pair<std::uint32_t, std::size_t>{0x0803C000, 16},
                                        {0x0803BFF8, 16},
                                        {0x0803FFF0, 16},
                                        {0x08000000, 0x40000}}) {
        for (const bool allow : {false, true}) {
            const hwio::Status written = hwio::device::checkFlashWrite(app, address, size, allow);
            ASSERT_FALSE(written) << std::hex << address;
            EXPECT_EQ(written.error().code, ErrorCode::FirmwareOutOfRange);
            EXPECT_EQ(written.error().message,
                      "This file would overwrite the STICKER's identity and settings "
                      "(0x0803C000-0x0803FFFF). Use a STICKER firmware image.");
        }
    }
    // The generic chip has no such range (it does not know it is a STICKER, D5).
    EXPECT_TRUE(hwio::device::checkFlashWrite(stm32Chip("stm32wle5-256k"), 0x0803C000, 16, false));
    // M6: FLASH_OPTR (and the rest of the FLASH interface) is never a memory-write target.
    const hwio::Status optr = hwio::device::checkMemoryWrite(app, 0x58004020, 4);
    ASSERT_FALSE(optr);
    EXPECT_EQ(optr.error().code, ErrorCode::TargetAddressOutOfRange);
    EXPECT_TRUE(hwio::device::checkMemoryWrite(app, 0x20000000, 4));
}

// ADR-0454: the unlock is gated by the family.
TEST(StickerProfile, UnlockIsGatedByTheFamily) {
    const hwio::Status sticker = hwio::device::checkUnlockAvailable(stickerApp());
    ASSERT_FALSE(sticker);
    EXPECT_EQ(sticker.error().code, ErrorCode::TargetUnlockNotAvailable);
    EXPECT_EQ(sticker.error().message, "Unlocking this chip is not available yet.");
    EXPECT_EQ(sticker.error().cause,
              "The unlock procedure for STM32WL chips has not been verified on hardware.");
    EXPECT_EQ(sticker.error().suggestion, "Contact HARDWARIO support.");
    EXPECT_FALSE(hwio::device::checkUnlockAvailable(stm32Chip("stm32wle5-256k")));
    EXPECT_TRUE(hwio::device::checkUnlockAvailable(stm32Chip("stm32l0-cat5-192k")));
    const hwio::Status nordic = hwio::device::checkUnlockAvailable(
        *hwio::device::findTarget(*ProfileRegistry::find("chester"), "app"));
    ASSERT_FALSE(nordic);
    EXPECT_EQ(nordic.error().code, ErrorCode::UsageInvalidArgument);
}

// ADR-0408 (F16): the GitHub-published SHA-256 of the 2.0.0 assets. The one-time download check
// of plan 0058 A5 is still open (it needs the user's OK).
TEST(StickerProfile, PreparedFirmwareEntries) {
    const TargetProfile& app = stickerApp();
    const auto release = hwio::device::designatedFirmwareOf(app);
    ASSERT_TRUE(release.has_value());
    const hwio::firmware::DesignatedFirmware entry =
        release.value_or(hwio::firmware::DesignatedFirmware{});
    EXPECT_EQ(entry.name, "STICKER");
    EXPECT_EQ(entry.version, "2.0.0");
    EXPECT_EQ(entry.url, "https://github.com/hardwario/sticker-firmware/releases/download/v2.0.0/"
                         "hio-sticker-v2.0.0-release.hex");
    EXPECT_EQ(hwio::firmware::toHex(entry.sha256),
              "b8e44421fec9becc1814685b327e862669bfa701490025537e5b06860c3fa3b0");
    EXPECT_EQ(entry.kind, hwio::firmware::FirmwareKind::AppHex);
    EXPECT_EQ(entry.cacheTag, "sticker");
    // D7: debug and provisioning, Expert mode only.
    ASSERT_EQ(app.expertFirmware.size(), 2U);
    EXPECT_EQ(app.expertFirmware[0].name, "STICKER debug");
    EXPECT_EQ(app.expertFirmware[0].url,
              "https://github.com/hardwario/sticker-firmware/releases/download/v2.0.0/"
              "hio-sticker-v2.0.0-debug.hex");
    EXPECT_EQ(hwio::firmware::toHex(app.expertFirmware[0].sha256),
              "31cfe6b5321e28abac6f2bbeeccad0f72accc4e05314657d8f3a29d44d365478");
    EXPECT_EQ(app.expertFirmware[1].name, "STICKER provisioning");
    EXPECT_EQ(app.expertFirmware[1].url,
              "https://github.com/hardwario/sticker-firmware/releases/download/v2.0.0/"
              "hio-sticker-v2.0.0-provisioning.hex");
    EXPECT_EQ(hwio::firmware::toHex(app.expertFirmware[1].sha256),
              "124463501eb35a7adda71650bab8491c24947d9b8dbbeac493b08095d042db5b");
    for (const auto& firmware : app.expertFirmware) {
        EXPECT_EQ(firmware.version, "2.0.0");
        EXPECT_EQ(firmware.kind, hwio::firmware::FirmwareKind::AppHex);
        EXPECT_EQ(firmware.cacheTag, "sticker");
    }
}

// ADR-0416 (plan 0059 "STICKER secrets"): every command the lists name is refused from remote
// (and over MCP, ADR-0453); reading a secret or the serial number passes.
TEST(StickerProfile, RefusedFromRemote) {
    const TargetProfile& app = stickerApp();
    EXPECT_TRUE(app.refuseRemoteSensitive);
    for (const std::string_view key :
         {"secret-key", "claim-token", "vendor-token", "lrw-nwkkey", "radio-appkey", "lrw-nwkskey",
          "lrw-appskey", "serial-number", "nonce-counter"}) {
        const std::string set = std::format("config {} 00112233445566778899aabbccddeeff", key);
        EXPECT_TRUE(hwio::device::refusedFromRemote(app, set)) << set;
        EXPECT_TRUE(hwio::device::refusedFromRemote(app, "  " + set)) << set;
    }
    for (const std::string_view command :
         {"settings erase", "settings vendor-reset", "settings vendor-reset 0011",
          "settings factory-reset", "nfc write 0 00", "nfc clear", "nfc regw 1 2"}) {
        EXPECT_TRUE(hwio::device::refusedFromRemote(app, command)) << command;
    }
    for (const std::string_view command :
         {"config show", "config secret-key", "config serial-number", "info show", "help",
          "settings", "nfc"}) {
        EXPECT_FALSE(hwio::device::refusedFromRemote(app, command)) << command;
    }
    // CHESTER keeps today's behaviour (ADR-0416).
    EXPECT_FALSE(hwio::device::refusedFromRemote(
        *hwio::device::findTarget(*ProfileRegistry::find("chester"), "app"), "settings erase"));
}

ConsoleLine line(Direction dir, std::string text) {
    ConsoleLine result;
    result.dir = dir;
    result.text = std::move(text);
    return result;
}

// ADR-0416 / ADR-0453: the console file (and every MCP reply) redacts the secret `config` lines,
// what the device prints and what was typed; the command history leaves the setters out.
TEST(StickerProfile, ConsoleRedaction) {
    const ConsoleRedaction redaction("sticker", "app");
    constexpr std::string_view key = "00112233445566778899aabbccddeeff";
    for (const std::string_view name : {"secret-key", "claim-token", "vendor-token", "lrw-nwkkey",
                                        "radio-appkey", "lrw-nwkskey", "lrw-appskey"}) {
        const std::string prefix = std::format("config {}", name);
        const auto out = redaction.redacted(line(Direction::Out, prefix + " " + std::string(key)));
        ASSERT_TRUE(out.has_value()) << prefix;
        EXPECT_EQ(out.value_or(""), prefix + " <redacted>");
        const auto typed = redaction.redacted(line(Direction::In, prefix + " " + std::string(key)));
        ASSERT_TRUE(typed.has_value()) << prefix;
        EXPECT_EQ(typed.value_or("").find(key), std::string::npos);
        EXPECT_TRUE(redaction.setsSecret(prefix + " " + std::string(key))) << prefix;
        // The history (ADR-0186) never stores a command with a sensitive prefix.
        EXPECT_TRUE(
            hwio::device::matchSensitiveCommand(prefix + " " + std::string(key),
                                                hwio::device::sensitivePrefixesOf("sticker", "app"))
                .has_value())
            << prefix;
    }
    const auto vendorReset =
        redaction.redacted(line(Direction::In, "settings vendor-reset " + std::string(key)));
    ASSERT_TRUE(vendorReset.has_value());
    EXPECT_EQ(vendorReset.value_or("").find(key), std::string::npos);
    // The shell's echo of a typed command (the empty prompt: no prompt before it).
    const auto echoed =
        redaction.redacted(line(Direction::Out, "settings vendor-reset " + std::string(key)));
    ASSERT_TRUE(echoed.has_value());
    EXPECT_EQ(echoed.value_or("").find(key), std::string::npos);
    EXPECT_FALSE(redaction.redacted(line(Direction::Out, "config serial-number 2159018247")));
    EXPECT_FALSE(redaction.redacted(line(Direction::Out, "Temperature: 21.5")));
}

} // namespace
