// Plan 0057 A1 / A2: the per-part memory, the UICR "debug open" data, the shared Nordic family data
// and the generic "Nordic chip" profile (`nrf`).

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/profile.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/hw/jlink/programmer.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

namespace {

using hwio::ErrorCode;
using hwio::device::ProfileRegistry;
using hwio::firmware::AddressRange;

const hwio::device::TargetProfile& target(std::string_view profileId, std::string_view id) {
    const auto* profile = ProfileRegistry::find(profileId);
    const auto* found = profile != nullptr ? hwio::device::findTarget(*profile, id) : nullptr;
    if (found == nullptr) {
        ADD_FAILURE() << "no target " << profileId << " " << id;
        return ProfileRegistry::find("chester")->targets.front();
    }
    return *found;
}

constexpr std::uint32_t kib = 1024;

TEST(NrfProfile, IsRegisteredWithEveryPyHardwarioFamily) {
    const auto* profile = ProfileRegistry::find("nrf");
    ASSERT_NE(profile, nullptr);
    EXPECT_EQ(profile->displayName, "Nordic chip");
    EXPECT_EQ(hwio::device::profileDisplayName(*profile).toStdString(), "Nordic chip");
    EXPECT_FALSE(profile->ble.has_value());
    EXPECT_EQ(profile->firmwareCatalogUrl, "https://firmware.hardwario.com/chester"); // D15 (b)
    std::set<std::string_view> ids;
    for (const auto& family : profile->targets) {
        ids.insert(family.id);
        EXPECT_EQ(family.id.find('-'), std::string_view::npos) << family.id;
    }
    EXPECT_EQ(ids,
              (std::set<std::string_view>{"nrf51", "nrf52", "nrf53", "nrf54h", "nrf54l", "nrf91"}));
    // Step 1 (ADR-0397): nRF52 and nRF91 only; the console target is a shipped family.
    for (const auto& family : profile->targets) {
        EXPECT_EQ(family.supported, family.id == "nrf52" || family.id == "nrf91") << family.id;
    }
    EXPECT_EQ(hwio::device::consoleTargetId(*profile), "nrf52");
}

TEST(NrfProfile, ShippedFamiliesShareTheChesterFamilyData) {
    const auto& nrf52 = target("nrf", "nrf52");
    const auto& nrf91 = target("nrf", "nrf91");
    const auto& app = target("chester", "app");
    const auto& lte = target("chester", "lte");
    for (const auto& [generic, chester] : {std::pair{&nrf52, &app}, std::pair{&nrf91, &lte}}) {
        EXPECT_EQ(generic->chipFamily.name, chester->chipFamily.name);
        EXPECT_EQ(generic->chipFamily.ficrPart, chester->chipFamily.ficrPart);
        EXPECT_EQ(generic->chipFamily.ficrVariant, chester->chipFamily.ficrVariant);
        EXPECT_EQ(generic->chipFamily.ctrlApIndex, chester->chipFamily.ctrlApIndex);
        EXPECT_EQ(generic->chipFamily.ctrlApIdr, chester->chipFamily.ctrlApIdr);
        EXPECT_EQ(generic->uicr, chester->uicr);
        EXPECT_EQ(generic->pibOffset, chester->pibOffset);
        EXPECT_EQ(generic->pibErasableWithUicr, chester->pibErasableWithUicr);
        EXPECT_EQ(generic->recoverImage, chester->recoverImage);
        EXPECT_EQ(generic->flash, chester->flash);
        EXPECT_EQ(generic->ram, chester->ram);
        EXPECT_EQ(generic->peripherals.data(), chester->peripherals.data());
        EXPECT_EQ(generic->writeDenied.data(), chester->writeDenied.data());
        // ADR-0403: code-only erase on every family, no HARDWARIO firmware assumed, auto speed.
        EXPECT_EQ(generic->defaultErase, hwio::device::EraseScope::Code);
        EXPECT_FALSE(generic->hashPrefixIsLog);
        EXPECT_FALSE(generic->defaultSpeedKhz.has_value());
        // ADR-0398: names first, then buffers 0 / 1 at once; CHESTER app the same indexes, but
        // only late (ADR-0424, below).
        EXPECT_EQ(generic->rttTerminal, "Terminal");
        EXPECT_EQ(generic->rttLogger, "Logger");
        EXPECT_EQ(generic->rttTerminalIndexFallback, 0);
        EXPECT_EQ(generic->rttLoggerIndexFallback, 1);
        EXPECT_FALSE(generic->rttLateIndexFallback);
        ASSERT_EQ(generic->connectionGuide.size(), 1U);
        EXPECT_EQ(generic->connectionGuide.front().illustrationSlot, "nrf-swd-cable");
    }
    EXPECT_EQ(app.rttTerminalIndexFallback, 0);
    EXPECT_EQ(app.rttLoggerIndexFallback, 1);
    EXPECT_TRUE(app.rttLateIndexFallback);
    EXPECT_FALSE(lte.rttTerminalIndexFallback.has_value()); // no console
    // The modem firmware is a target property, not the id `lte`.
    EXPECT_TRUE(lte.modemFirmware);
    EXPECT_TRUE(nrf91.modemFirmware);
    EXPECT_FALSE(app.modemFirmware);
    EXPECT_FALSE(nrf52.modemFirmware);
    EXPECT_FALSE(target("chester", "lrw").modemFirmware);
}

TEST(NrfProfile, PartsAreUniqueAndInsideTheirFamily) {
    const auto* profile = ProfileRegistry::find("nrf");
    ASSERT_NE(profile, nullptr);
    std::set<std::uint32_t> parts;
    std::set<std::string_view> jlinkNames;
    for (const auto& family : profile->targets) {
        EXPECT_LE(family.parts.size(), 16U) << family.id; // plan 0057 Bounds
        for (const auto& part : family.parts) {
            EXPECT_TRUE(parts.insert(part.part).second) << family.id << " " << part.part;
            EXPECT_TRUE(jlinkNames.insert(part.jlinkDevice).second) << part.jlinkDevice;
            EXPECT_EQ(hwio::device::findPart(family, part.part), &part);
            // The target's ranges are the largest part's: every part lies inside them.
            const AddressRange flash = hwio::device::flashOf(family, &part);
            const AddressRange ram = hwio::device::ramOf(family, &part);
            EXPECT_FALSE(flash.empty()) << part.displayName;
            EXPECT_TRUE(family.flash.contains(flash)) << part.displayName;
            EXPECT_TRUE(family.ram.contains(ram)) << part.displayName;
            EXPECT_FALSE(flash.overlaps(family.uicr)) << part.displayName;
        }
        if (family.supported) {
            ASSERT_FALSE(family.parts.empty()) << family.id;
            const auto& first = family.parts.front();
            EXPECT_EQ(hwio::device::flashOf(family, &first), family.flash) << family.id;
            EXPECT_EQ(hwio::device::ramOf(family, &first), family.ram) << family.id;
        }
    }
}

TEST(NrfProfile, Nrf52Parts) {
    const auto& nrf52 = target("nrf", "nrf52");
    EXPECT_EQ(nrf52.jlinkDevice, "nRF52840_xxAA");
    EXPECT_EQ(nrf52.flash, (AddressRange{.start = 0, .end = std::uint64_t{1024} * kib}));
    EXPECT_EQ(nrf52.ram, (AddressRange{.start = 0x20000000, .end = 0x20040000}));
    struct Expected {
        std::uint32_t part;
        std::string_view jlink;
        std::uint32_t flashKib;
        std::uint32_t ramKib;
    };
    for (const Expected& expected :
         {Expected{.part = 0x52840, .jlink = "nRF52840_xxAA", .flashKib = 1024, .ramKib = 256},
          Expected{.part = 0x52833, .jlink = "nRF52833_xxAA", .flashKib = 512, .ramKib = 128},
          Expected{.part = 0x52820, .jlink = "nRF52820_xxAA", .flashKib = 256, .ramKib = 32},
          Expected{.part = 0x52811, .jlink = "nRF52811_xxAA", .flashKib = 192, .ramKib = 24},
          Expected{.part = 0x52810, .jlink = "nRF52810_xxAA", .flashKib = 192, .ramKib = 24},
          Expected{.part = 0x52805, .jlink = "nRF52805_xxAA", .flashKib = 192, .ramKib = 24}}) {
        const auto* part = hwio::device::findPart(nrf52, expected.part);
        ASSERT_NE(part, nullptr) << expected.part;
        EXPECT_EQ(part->jlinkDevice, expected.jlink);
        EXPECT_EQ(hwio::device::flashOf(nrf52, part),
                  (AddressRange{.start = 0, .end = std::uint64_t{expected.flashKib} * kib}));
        EXPECT_EQ(hwio::device::ramOf(nrf52, part),
                  (AddressRange{.start = 0x20000000,
                                .end = 0x20000000 + (std::uint64_t{expected.ramKib} * kib)}));
    }
    // nRF52832 xxAA / xxAB share 0x52832: not listed until Phase 0 (P0.1) tells them apart.
    EXPECT_EQ(hwio::device::findPart(nrf52, 0x52832), nullptr);
    EXPECT_EQ(hwio::device::findPart(nrf52, 0x9120), nullptr);
}

TEST(NrfProfile, Nrf91Parts) {
    const auto& nrf91 = target("nrf", "nrf91");
    EXPECT_EQ(nrf91.jlinkDevice, "nRF9151_xxCA");
    ASSERT_EQ(nrf91.parts.size(), 2U);
    EXPECT_EQ(hwio::device::findPart(nrf91, 0x9120)->displayName, "nRF9151");
    EXPECT_EQ(hwio::device::findPart(nrf91, 0x9160)->jlinkDevice, "nRF9160_xxAA");
    // nRF9161 / nRF9131: the FICR value at 0x00FF0140 is unknown (A9).
    EXPECT_EQ(hwio::device::findPart(nrf91, 0x9161), nullptr);
    EXPECT_EQ(hwio::device::findPart(nrf91, 0x9131), nullptr);
    EXPECT_EQ(hwio::device::pibRange(nrf91).start, 0x00FF8108U);
    EXPECT_EQ(nrf91.recoverImage, hwio::device::RecoverImage::Nrf91DisableApProtect);
}

TEST(NrfProfile, UnsupportedFamiliesHaveNoChipData) {
    for (const std::string_view id : {"nrf51", "nrf53", "nrf54h", "nrf54l"}) {
        const auto& family = target("nrf", id);
        EXPECT_FALSE(family.supported) << id;
        EXPECT_TRUE(family.parts.empty()) << id;
        EXPECT_TRUE(family.jlinkDevice.empty()) << id;
        EXPECT_TRUE(family.rttTerminal.empty()) << id;
        EXPECT_TRUE(family.flash.empty()) << id;
        EXPECT_TRUE(family.ram.empty()) << id;
        EXPECT_EQ(family.chipFamily.ficrPart, 0U) << id;
        EXPECT_EQ(family.chipFamily.ctrlApIndex, 0U) << id;
        EXPECT_EQ(family.chipFamily.recoverKind, hwio::jlink::RecoverKind::None) << id;
        EXPECT_FALSE(family.chipFamily.name.empty()) << id;
        const hwio::Error error = hwio::device::familyNotSupportedError(family);
        EXPECT_EQ(error.code, ErrorCode::TargetFamilyNotSupported);
        EXPECT_EQ(error.cause, hwio::makeError(ErrorCode::TargetFamilyNotSupported).cause);
    }
    const hwio::Error error = hwio::device::familyNotSupportedError(target("nrf", "nrf54h"));
    EXPECT_EQ(error.message, "HARDWARIO Monitor cannot program nRF54H chips yet.");
    EXPECT_EQ(error.suggestion, "Use nRF Util (`nrfutil device`) for nRF54H chips.");
    EXPECT_EQ(error.detail, "target nrf54h is not supported yet");
}

// ADR-0399 (D9): the UICR "debug open" data and the MDK's hardened-APPROTECT revision table.
TEST(NrfProfile, UicrDebugOpenWords) {
    const auto& nrf52 = target("nrf", "nrf52");
    struct Revisions {
        std::uint32_t part;
        std::uint32_t config;
        std::uint32_t lastUnhardened; // every revision up to it is not hardened
    };
    for (const Revisions& r :
         {Revisions{.part = 0x52840, .config = 0x08, .lastUnhardened = 0x04},
          Revisions{.part = 0x52833, .config = 0x0D, .lastUnhardened = 0x00},
          Revisions{.part = 0x52820, .config = 0x10, .lastUnhardened = 0x02},
          Revisions{.part = 0x52811, .config = 0x0E, .lastUnhardened = 0x00},
          Revisions{.part = 0x52810, .config = 0x0A, .lastUnhardened = 0x01},
          Revisions{.part = 0x52805, .config = 0x0F, .lastUnhardened = 0x00}}) {
        const auto* part = hwio::device::findPart(nrf52, r.part);
        ASSERT_NE(part, nullptr);
        ASSERT_TRUE(part->uicrDebugOpen.has_value()) << r.part;
        const hwio::device::UicrUnlockWord word =
            part->uicrDebugOpen.value_or(hwio::device::UicrUnlockWord{});
        EXPECT_EQ(word.address, 0x10001208U);
        EXPECT_EQ(word.value, 0x5AU);
        EXPECT_EQ(word.mask, 0xFFU);
        ASSERT_TRUE(word.hardenedWhen.has_value());
        const hwio::device::HardenedApProtectRule rule =
            word.hardenedWhen.value_or(hwio::device::HardenedApProtectRule{});
        EXPECT_EQ(rule.configAddress, 0x10000130U);
        EXPECT_EQ(rule.revisionAddress, 0x10000134U);
        for (std::uint32_t revision = 0; revision <= r.lastUnhardened; ++revision) {
            EXPECT_FALSE(hwio::device::hasHardenedApProtect(word, r.config, revision))
                << r.part << " rev " << revision;
        }
        EXPECT_TRUE(hwio::device::hasHardenedApProtect(word, r.config, r.lastUnhardened + 1))
            << r.part;
        EXPECT_TRUE(hwio::device::hasHardenedApProtect(word, r.config, 0xFF)) << r.part;
        // Another chip configuration is not this part's: not hardened (as the MDK).
        EXPECT_FALSE(hwio::device::hasHardenedApProtect(word, 0x01, 0xFF)) << r.part;
    }
    const auto& nrf91 = target("nrf", "nrf91");
    const auto& nrf9151Word = hwio::device::findPart(nrf91, 0x9120)->uicrDebugOpen;
    ASSERT_TRUE(nrf9151Word.has_value());
    const hwio::device::UicrUnlockWord nrf9151 =
        nrf9151Word.value_or(hwio::device::UicrUnlockWord{});
    EXPECT_EQ(nrf9151.address, 0x00FF8000U);
    EXPECT_EQ(nrf9151.value, 0x50FA50FAU);
    EXPECT_EQ(nrf9151.mask, 0xFFFFFFFFU);
    EXPECT_FALSE(nrf9151.hardenedWhen.has_value());
    EXPECT_TRUE(hwio::device::hasHardenedApProtect(nrf9151, 0, 0));
    EXPECT_FALSE(hwio::device::findPart(nrf91, 0x9160)->uicrDebugOpen.has_value());
    // D9b: CHESTER stays as it is.
    for (const std::string_view id : {"app", "lte"}) {
        for (const auto& part : target("chester", id).parts) {
            EXPECT_FALSE(part.uicrDebugOpen.has_value()) << part.displayName;
            EXPECT_FALSE(part.flash.has_value()) << part.displayName;
            EXPECT_FALSE(part.ram.has_value()) << part.displayName;
        }
    }
}

// ADR-0395: with the identified part, the memory checks use its ranges; without it the family's.
TEST(NrfProfile, ChecksUseThePartsMemory) {
    const auto& nrf52 = target("nrf", "nrf52");
    const auto* nrf52833 = hwio::device::findPart(nrf52, 0x52833);
    ASSERT_NE(nrf52833, nullptr);
    EXPECT_EQ(hwio::device::flashOf(nrf52, nullptr), nrf52.flash);
    EXPECT_EQ(hwio::device::ramOf(nrf52, nullptr), nrf52.ram);
    // RAM 128 KiB: 0x20020000 is beyond it.
    EXPECT_TRUE(hwio::device::checkMemoryWrite(nrf52, 0x20020000, 4));
    const hwio::Status ram = hwio::device::checkMemoryWrite(nrf52, 0x20020000, 4, nrf52833);
    ASSERT_FALSE(ram);
    EXPECT_EQ(ram.error().code, ErrorCode::TargetAddressOutOfRange);
    EXPECT_EQ(ram.error().detail, "requested 0x20020000-0x20020004; allowed 0x20000000-0x20020000, "
                                  "0x40000000-0x60000000, 0xE0000000-0xE0100000");
    EXPECT_TRUE(hwio::device::checkMemoryWrite(nrf52, 0x2001FFFC, 4, nrf52833));
    // Flash 512 KiB: 0x80000 is beyond it; the UICR is the same.
    EXPECT_TRUE(hwio::device::checkFlashWrite(nrf52, 0x80000, 16, false));
    const hwio::Status flash = hwio::device::checkFlashWrite(nrf52, 0x80000, 16, false, nrf52833);
    ASSERT_FALSE(flash);
    EXPECT_EQ(flash.error().code, ErrorCode::FirmwareOutOfRange);
    EXPECT_TRUE(hwio::device::checkFlashWrite(nrf52, 0x7FFF0, 16, false, nrf52833));
    EXPECT_TRUE(hwio::device::checkFlashWrite(nrf52, 0x10001000, 4, true, nrf52833));
    // CHESTER: the part has no override, the target's ranges.
    const auto& app = target("chester", "app");
    EXPECT_EQ(hwio::device::flashOf(app, hwio::device::findPart(app, 0x52840)), app.flash);
    EXPECT_EQ(hwio::device::ramOf(app, hwio::device::findPart(app, 0x52840)), app.ram);
}

} // namespace
