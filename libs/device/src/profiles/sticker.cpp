// HARDWARIO STICKER: configured over NFC (plan/features/0041-sticker-nfc-backend-cli.md,
// ADR-0340, ADR-0345) and flashed over J-Link (plan/features/0058-sticker-jlink-flashing.md,
// ADR-0405, amends ADR-0345). The NFC facts are those of the firmware 2.0 mailbox
// (sticker-firmware v2.0.0, app_nfc.c timings; Manager docs/mailbox.md §9). The J-Link target
// `app` is the STM32WLE5CC (generic part stm32wle5-256k) whose `storage` NVS partition holds the
// identity (serial number, keys, claim token, LoRaWAN keys, configuration) and is never written
// or erased by normal flashing (ADR-0407).
//
// UNVERIFIED until Phase 0 of plan 0058 (built from the plan's assumption or stated fallback,
// ADR-0454): the STM32WL identification and unlock sequence (unlock gated: unlockVerified =
// false), connect under reset (Fallback, P0.3), the RTT buffer names "Terminal" / "Logger" and the
// empty prompt (P0.6), the reset after flashing as for STM32L0 (P0.7), automatic SWD speed (P0.8),
// the 60 s wake window (P0.10), "Erase firmware" by programming 0xFF over the writable range
// (P0.5).

#include "hwio/device/profile.h"
#include "hwio/firmware/designated_firmware.h"
#include "hwio/firmware/firmware_image.h"
#include "profiles.h"
#include "stm32_parts.h"

#include <QtTranslation>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>

namespace hwio::device::profiles {

namespace {

constexpr std::array<std::uint32_t, 1> configVersions{4}; // app_config.yml module.version

// ---- J-Link target `app` (plan 0058) ----------------------------------------------------------

// F13: JP1, 2 x 5 1.27 mm Cortex Debug header (pin 1 VDD, 2 SWDIO, 3 / 5 GND, 4 SWCLK, 10 RESET).
// The illustration is a placeholder until HARDWARIO provides a photo (D20).
constexpr std::array stickerGuide{
    ConnectionGuideStep{
        .id = "cable",
        .illustrationSlot = "sticker-swd-cable",
        .titleSourceText = QT_TRANSLATE_NOOP("hwio::device", "Cable"),
        .bodySourceText = QT_TRANSLATE_NOOP(
            "hwio::device",
            "Connect the J-Link to the 10-pin SWD connector of the STICKER (1.27 mm, pin 1 = "
            "VDD). Insert a charged battery: the J-Link needs the STICKER's supply on pin 1."),
    },
};

// F5: `storage` (Zephyr NVS, 16 KiB at 0x0803C000) holds the identity; `code` and `history`
// (0x08000000-0x0803C000) are the writable range.
constexpr std::uint32_t storageStart = 0x0803C000;
constexpr std::uint32_t flashEnd = 0x08040000;
constexpr std::array stickerPreserved{
    firmware::AddressRange{.start = storageStart, .end = flashEnd},
};

// F16 (ADR-0408): STICKER 2.0.0, the GitHub-published SHA-256 of each asset. The one-time
// download check (digest against the file and SHA256SUMS, address ranges U7) is plan 0058 A5 and
// still open.
constexpr firmware::DesignatedFirmware stickerRelease{
    .name = "STICKER",
    .version = "2.0.0",
    .url = "https://github.com/hardwario/sticker-firmware/releases/download/v2.0.0/"
           "hio-sticker-v2.0.0-release.hex",
    .sha256 =
        firmware::sha256FromHex("b8e44421fec9becc1814685b327e862669bfa701490025537e5b06860c3fa3b0"),
    .kind = firmware::FirmwareKind::AppHex,
    .cacheTag = "sticker",
};
// D7: Expert mode only - the debug image (console over J-Link) and the provisioning image
// (HARDWARIO staff; its RTT shell can change the identity).
constexpr std::array stickerExpertFirmware{
    firmware::DesignatedFirmware{
        .name = "STICKER debug",
        .version = "2.0.0",
        .url = "https://github.com/hardwario/sticker-firmware/releases/download/v2.0.0/"
               "hio-sticker-v2.0.0-debug.hex",
        .sha256 = firmware::sha256FromHex(
            "31cfe6b5321e28abac6f2bbeeccad0f72accc4e05314657d8f3a29d44d365478"),
        .kind = firmware::FirmwareKind::AppHex,
        .cacheTag = "sticker",
    },
    firmware::DesignatedFirmware{
        .name = "STICKER provisioning",
        .version = "2.0.0",
        .url = "https://github.com/hardwario/sticker-firmware/releases/download/v2.0.0/"
               "hio-sticker-v2.0.0-provisioning.hex",
        .sha256 = firmware::sha256FromHex(
            "124463501eb35a7adda71650bab8491c24947d9b8dbbeac493b08095d042db5b"),
        .kind = firmware::FirmwareKind::AppHex,
        .cacheTag = "sticker",
    },
};

// ADR-0416 / ADR-0453 (plan 0059 "STICKER secrets", F34, F35, F44): the debug shell's secret
// `config` keys and `settings vendor-reset` (its argument is the new key) are redacted in the
// command history, the console file, a remote relay and every MCP reply; output lines that start
// with the secret keys (`config show` prints them without a colon) are redacted too.
constexpr std::array<std::string_view, 8> stickerSensitiveCommands{
    "config secret-key",   "config claim-token", "config vendor-token", "config lrw-nwkkey",
    "config radio-appkey", "config lrw-nwkskey", "config lrw-appskey",  "settings vendor-reset",
};
constexpr std::array<std::string_view, 7> stickerSensitiveOutput{
    "config secret-key",   "config claim-token", "config vendor-token", "config lrw-nwkkey",
    "config radio-appkey", "config lrw-nwkskey", "config lrw-appskey",
};
// Not secret, but setting them breaks the NFC access (F44): refused with an argument.
constexpr std::array<std::string_view, 2> stickerRefusedSetters{
    "config serial-number",
    "config nonce-counter",
};
// Destroy the identity or the tag state (F35): refused with or without arguments.
constexpr std::array<std::string_view, 6> stickerRefusedCommands{
    "settings erase", "settings vendor-reset", "settings factory-reset", "nfc write", "nfc clear",
    "nfc regw",
};

consteval TargetProfile stickerApp() {
    TargetProfile target = stm32Target(stm32PartIndex("stm32wle5-256k"), "app",
                                       QT_TRANSLATE_NOOP("hwio::device", "STICKER"), stickerGuide,
                                       stickerRelease, EraseScope::Code);
    // D14 (U8, unverified until P0.6): debug / provisioning firmware has a Zephyr shell on RTT
    // buffer 0 and the log on buffer 1 with an empty prompt (commands end by the silence rule of
    // ADR-0175); release firmware has no RTT.
    target.rttTerminal = "Terminal";
    target.rttLogger = "Logger";
    target.shellPrompt = "";
    // ADR-0407: the writable range is code + history; `storage` is preserved.
    constexpr firmware::AddressRange writable{.start = stm32FlashStart, .end = storageStart};
    target.flash = writable; // target-range-ok: defines the target's range
    target.preserved = stickerPreserved;
    // ADR-0410 (unverified until P0.3 / P0.10): connect under reset as a fallback, then a 60 s
    // window for the user to reinsert the battery.
    target.connectUnderReset = ConnectUnderReset::Fallback;
    target.wakeRetry = std::chrono::seconds(60);
    target.refuseFullEraseOverMcp = true; // ADR-0452
    target.expertFirmware = stickerExpertFirmware;
    target.sensitiveCommandPrefixes = stickerSensitiveCommands;
    target.sensitiveOutputPrefixes = stickerSensitiveOutput;
    target.refuseRemoteSensitive = true;
    target.remoteRefusedSetters = stickerRefusedSetters;
    target.remoteRefusedCommands = stickerRefusedCommands;
    return target;
}

constexpr std::array stickerTargets{stickerApp()};

} // namespace

constinit const DeviceProfile sticker{
    .id = "sticker",
    .displayName = "STICKER",
    .targets = stickerTargets,
    .firmwareCatalogUrl = "",
    .powerHintSourceText =
        QT_TRANSLATE_NOOP("hwio::device", "Insert a charged battery into STICKER."),
    .ble = std::nullopt,
    .firmwareDocsUrl = {},
    .nfc =
        NfcProfile{
            .tagFamily = "ST25DV04K",
            .configVersions = configVersions,
            .replyTimeout = std::chrono::milliseconds(2000),
            .sampleTimeout = std::chrono::milliseconds(3000),
            .historyTimeout = std::chrono::milliseconds(4000),
            .sessionMax = std::chrono::milliseconds(120000),
            .idle = std::chrono::milliseconds(3000),
            .rebootWait = std::chrono::milliseconds(130000),
            .fieldCycleOff = std::chrono::milliseconds(300),
        },
};

} // namespace hwio::device::profiles
