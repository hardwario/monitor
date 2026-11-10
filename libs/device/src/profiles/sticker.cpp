// HARDWARIO STICKER, configured over NFC (plan/features/0041-sticker-nfc-backend-cli.md,
// ADR-0340, ADR-0345). It has no J-Link targets in Monitor (no flashing, ADR-0340): the profile
// carries only the NFC facts of the firmware 2.0 mailbox (sticker-firmware v2.0.0, app_nfc.c
// timings; Manager docs/mailbox.md §9).

#include "hwio/device/profile.h"
#include "profiles.h"

#include <QtTranslation>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

namespace hwio::device::profiles {

namespace {

constexpr std::array<std::uint32_t, 1> configVersions{4}; // app_config.yml module.version

} // namespace

constinit const DeviceProfile sticker{
    .id = "sticker",
    .displayName = "STICKER",
    .targets = {},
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
