// Plan 0058 A2 / A4 / A6 / A7 (ADR-0405, ADR-0407, ADR-0410, ADR-0454): the STICKER J-Link target
// (`sticker` profile, target `app`, STM32WLE5CC) through real sessions against the fake J-Link
// library's STM32WL model: flashing keeps the `storage` range, the firmware-only erase keeps it and
// the full erase clears it, an image with records in `storage` is refused, the Stop2 wake window
// and connect under reset, the gated unlock (target.unlock_not_available) and - with a test-only
// profile whose family has unlockVerified set - the STM32WL unlock path of the device layer.

#include "fake_usb_probe_scanner.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/device_session.h"
#include "hwio/device/operation.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_registry.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/firmware/program_progress.h"
#include "hwio/hw/jlink/library_locator.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using hwio::ErrorCode;
using hwio::device::DeviceProfile;
using hwio::device::DeviceSession;
using hwio::device::EraseScope;
using hwio::device::OperationHint;
using hwio::device::OperationProgress;
using hwio::device::OperationResult;
using hwio::device::SessionOptions;
using hwio::device::SessionRegistry;
using hwio::device::TargetProfile;
using hwio::firmware::ProgramPhase;
using namespace std::chrono_literals;

constexpr std::uint32_t storage = 0x0803C000;
// 16 bytes of the STICKER's identity in `storage` (no real key).
constexpr const char* storageHex = "5354494b4552000102030405060708ff";

// A test-only copy of the STICKER profile whose family has unlockVerified set (ADR-0454: the
// device-level unlock path of STM32WL is tested only like this until Phase 0 P0.4).
const DeviceProfile& verifiedSticker() {
    static const TargetProfile target = [] {
        TargetProfile copy =
            *hwio::device::findTarget(*hwio::device::ProfileRegistry::find("sticker"), "app");
        if (copy.stm32) {
            copy.stm32->unlockVerified = true;
        }
        return copy;
    }();
    static const std::array<TargetProfile, 1> targets{target};
    static const DeviceProfile profile{.id = "sticker",
                                       .displayName = "STICKER",
                                       .targets = targets,
                                       .firmwareCatalogUrl = "",
                                       .powerHintSourceText = "",
                                       .ble = std::nullopt,
                                       .firmwareDocsUrl = {}};
    return profile;
}

class StickerJLink : public ::testing::Test {
protected:
    void SetUp() override {
        m_registry = std::make_unique<SessionRegistry>(hwio::device::RegistryOptions{
            .instanceRoot = root() / "instances",
            .lockDirectory = root() / "locks",
            .consoleDirectory = root() / "console",
            .usbScanner = std::make_shared<hwio::test::FakeUsbProbeScanner>()});
    }
    void TearDown() override {
        m_session.reset();
        qunsetenv("HWIO_FAKE_JLINK_SCENARIO");
    }

    // One probe on a STICKER; `extra` extends the chip object.
    void useSticker(int rdp, const std::string& extra = "") {
        const std::string json = std::format(
            R"({{"probes": [{{"serialNumber": 58, "product": "Test Probe",
                "chip": {{"family": "stm32wl", "rdp": {},
                         "memory": [{{"address": {}, "hex": "{}"}},
                                    {{"address": 134217728, "hex": "0102030405060708"}}]{}}}}}]}})",
            rdp, storage, storageHex, extra);
        const QString path = m_dir.filePath(QStringLiteral("scenario.json"));
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QByteArray::fromStdString(json));
        file.close();
        qputenv("HWIO_FAKE_JLINK_SCENARIO", path.toUtf8());
    }

    [[nodiscard]] fs::path root() const { return {m_dir.path().toStdString()}; }

    DeviceSession& open(const DeviceProfile* profile = nullptr,
                        std::optional<std::chrono::seconds> wakeWindow = std::nullopt) {
        SessionOptions options;
        options.profile =
            profile != nullptr ? profile : hwio::device::ProfileRegistry::find("sticker");
        options.targetId = "app";
        options.probeSn = 58;
        options.speedKhz = 2000;
        options.latencyMs = 10;
        options.attachRtt = false;
        options.consoleFile = fs::path();
        options.wakeWindow = wakeWindow;
        auto session = DeviceSession::open(
            *m_registry, hwio::jlink::LibraryLocation{.path = fs::path(HWIO_FAKE_JLINK_LIBRARY)},
            options);
        EXPECT_TRUE(session) << (session ? std::string() : session.error().message);
        m_session = std::move(*session);
        return *m_session;
    }

    OperationResult run(hwio::Result<hwio::device::OperationId> id) {
        EXPECT_TRUE(id) << (id ? std::string() : id.error().detail);
        if (!id) {
            return OperationResult{};
        }
        return hwio::device::waitForOperation(
            *m_session, *id,
            [this](const OperationProgress& progress) { m_phases.push_back(progress.phase); });
    }

    std::vector<std::byte> read(std::uint32_t address, std::size_t size) {
        const OperationResult result = run(m_session->readMemory("app", address, size));
        EXPECT_TRUE(result.status) << result.status.error().detail;
        return result.data;
    }

    static std::shared_ptr<const hwio::firmware::FirmwareImage> image(std::uint32_t address,
                                                                      std::size_t size) {
        std::vector<hwio::firmware::Segment> segments;
        segments.push_back(hwio::firmware::Segment{
            .address = address, .data = std::vector<std::byte>(size, std::byte{0x5A})});
        return std::make_shared<const hwio::firmware::FirmwareImage>(
            *hwio::firmware::FirmwareImage::fromSegments(std::move(segments)));
    }

    static std::vector<std::byte> identity() {
        const QByteArray bytes = QByteArray::fromHex(storageHex);
        std::vector<std::byte> out;
        for (const char c : bytes) {
            out.push_back(static_cast<std::byte>(c));
        }
        return out;
    }

    [[nodiscard]] bool sawPhase(ProgramPhase phase) const {
        return std::ranges::find(m_phases, phase) != m_phases.end();
    }

private:
    QTemporaryDir m_dir;
    std::unique_ptr<SessionRegistry> m_registry;
    std::unique_ptr<DeviceSession> m_session;
    std::vector<ProgramPhase> m_phases;
};

// ADR-0407: the flash loader erases only the pages the image touches; `storage` stays.
TEST_F(StickerJLink, FlashKeepsTheIdentity) {
    useSticker(0);
    DeviceSession& session = open();
    const OperationResult flashed =
        run(session.flash("app", image(0x08000000, 4096), hwio::device::FlashOptions{}));
    ASSERT_TRUE(flashed.status) << flashed.status.error().detail;
    ASSERT_TRUE(flashed.chip.has_value());
    EXPECT_EQ(flashed.chip.value_or(hwio::jlink::ChipInfo{}).devId, 0x497);
    // ADR-0410: after a flash the probe should be disconnected (the STICKER cannot sleep).
    EXPECT_EQ(flashed.hint, OperationHint::DisconnectProbe);
    EXPECT_EQ(read(storage, 16), identity());
    EXPECT_EQ(read(0x08000000, 4), std::vector<std::byte>(4, std::byte{0x5A}));
}

// ADR-0407 (D9): an image with records in `storage` is refused before the device is touched.
TEST_F(StickerJLink, AnImageThatWritesTheIdentityIsRefused) {
    useSticker(0);
    DeviceSession& session = open();
    const OperationResult refused =
        run(session.flash("app", image(storage - 8, 16), hwio::device::FlashOptions{}));
    ASSERT_FALSE(refused.status);
    EXPECT_EQ(refused.status.error().code, ErrorCode::FirmwareOutOfRange);
    EXPECT_EQ(refused.status.error().message,
              "This file would overwrite the STICKER's identity and settings "
              "(0x0803C000-0x0803FFFF). Use a STICKER firmware image.");
    EXPECT_EQ(read(storage, 16), identity());
}

// D8: no "erase the whole chip first" on a target with preserved ranges, also not through the API.
TEST_F(StickerJLink, FlashWithEraseAllIsRefused) {
    useSticker(0);
    DeviceSession& session = open();
    const OperationResult refused = run(session.flash(
        "app", image(0x08000000, 16), hwio::device::FlashOptions{.halt = false, .eraseAll = true}));
    ASSERT_FALSE(refused.status);
    EXPECT_EQ(refused.status.error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_EQ(read(storage, 16), identity());
}

// D11: EraseScope::Code programs 0xFF over the writable range and keeps `storage`; All is the
// mass erase that makes the STICKER factory-blank.
TEST_F(StickerJLink, EraseScopes) {
    useSticker(0);
    DeviceSession& session = open();
    const OperationResult code = run(session.erase("app", EraseScope::Code));
    ASSERT_TRUE(code.status) << code.status.error().detail;
    EXPECT_EQ(read(0x08000000, 8), std::vector<std::byte>(8, std::byte{0xFF}));
    EXPECT_EQ(read(storage - 8, 8), std::vector<std::byte>(8, std::byte{0xFF}));
    EXPECT_EQ(read(storage, 16), identity());
    const OperationResult all = run(session.erase("app", EraseScope::All));
    ASSERT_TRUE(all.status) << all.status.error().detail;
    EXPECT_EQ(read(storage, 16), std::vector<std::byte>(16, std::byte{0xFF}));
}

// ADR-0454: the STM32WL unlock is switched off until Phase 0 P0.4; the chip is not touched.
TEST_F(StickerJLink, UnlockIsNotAvailableYet) {
    useSticker(1);
    DeviceSession& session = open();
    const OperationResult unlocked = run(session.unlock("app"));
    ASSERT_FALSE(unlocked.status);
    EXPECT_EQ(unlocked.status.error().code, ErrorCode::TargetUnlockNotAvailable);
    EXPECT_EQ(unlocked.status.error().message, "Unlocking this chip is not available yet.");
    // Still protected: a flash names the identity and offers no unlock.
    const OperationResult flashed =
        run(session.flash("app", image(0x08000000, 16), hwio::device::FlashOptions{}));
    ASSERT_FALSE(flashed.status);
    EXPECT_EQ(flashed.status.error().code, ErrorCode::TargetProtected);
    EXPECT_NE(flashed.status.error().message.find("serial number, keys and configuration"),
              std::string::npos)
        << flashed.status.error().message;
    EXPECT_EQ(flashed.status.error().suggestion.find("unlock`"), std::string::npos)
        << flashed.status.error().suggestion;
}

// The test-only profile with unlockVerified: RDP 1 -> 0 with the STM32WL sequence; the chip
// mass-erases itself (the identity is gone, ADR-0407).
TEST_F(StickerJLink, VerifiedFamilyUnlocksAndErasesTheChip) {
    useSticker(1);
    DeviceSession& session = open(&verifiedSticker());
    const OperationResult unlocked = run(session.unlock("app"));
    ASSERT_TRUE(unlocked.status) << unlocked.status.error().detail;
    ASSERT_TRUE(unlocked.chip.has_value());
    EXPECT_EQ(unlocked.chip.value_or(hwio::jlink::ChipInfo{}).rdpLevel, 0);
    EXPECT_EQ(read(storage, 16), std::vector<std::byte>(16, std::byte{0xFF}));
    EXPECT_EQ(read(0x08000000, 8), std::vector<std::byte>(8, std::byte{0xFF}));
    // An unprotected chip: nothing to do.
    const OperationResult again = run(session.unlock("app"));
    ASSERT_TRUE(again.status) << again.status.error().detail;
}

// ADR-0410: a release STICKER in Stop2 answers only after the battery is reinserted; the
// operation waits in WaitingForWake and flashes as soon as the chip answers.
TEST_F(StickerJLink, WaitsForTheStickerToWake) {
    // 8 s after JLINKARM_Open: the macOS release runner reached the first connect after 2.5 s.
    useSticker(0, R"(, "asleepUntilMs": 8000)");
    DeviceSession& session = open();
    const OperationResult flashed =
        run(session.flash("app", image(0x08000000, 64), hwio::device::FlashOptions{}));
    ASSERT_TRUE(flashed.status) << flashed.status.error().detail;
    EXPECT_TRUE(sawPhase(ProgramPhase::WaitingForWake));
    EXPECT_EQ(read(storage, 16), identity());
}

// The wake window is bounded; afterwards target.connect_failed names the battery.
TEST_F(StickerJLink, TheWakeWindowEnds) {
    useSticker(0, R"(, "asleepUntilMs": 600000)");
    DeviceSession& session = open(nullptr, 2s);
    const OperationResult flashed =
        run(session.flash("app", image(0x08000000, 64), hwio::device::FlashOptions{}));
    ASSERT_FALSE(flashed.status);
    EXPECT_EQ(flashed.status.error().code, ErrorCode::TargetConnectFailed);
    EXPECT_NE(flashed.status.error().suggestion.find("insert it again"), std::string::npos)
        << flashed.status.error().suggestion;
    EXPECT_TRUE(sawPhase(ProgramPhase::WaitingForWake));
}

// ADR-0410 (connect under reset = Fallback): with RESET wired the sleeping chip answers to the one
// retry under reset; no wake window is needed.
TEST_F(StickerJLink, ConnectUnderResetReachesASleepingSticker) {
    useSticker(0, R"(, "asleepUntilMs": 600000, "resetWired": true)");
    DeviceSession& session = open(nullptr, 2s);
    const OperationResult flashed =
        run(session.flash("app", image(0x08000000, 64), hwio::device::FlashOptions{}));
    ASSERT_TRUE(flashed.status) << flashed.status.error().detail;
    EXPECT_FALSE(sawPhase(ProgramPhase::WaitingForWake));
}

// SessionOptions::wakeWindow is bounded (CLI --wait-for-wake: at most 300 s).
TEST(StickerWakeWindow, LongerThanTheMaximumIsRefused) {
    QTemporaryDir dir;
    SessionRegistry registry(hwio::device::RegistryOptions{
        .instanceRoot = fs::path(dir.path().toStdString()) / "instances",
        .lockDirectory = fs::path(dir.path().toStdString()) / "locks",
        .consoleDirectory = fs::path(dir.path().toStdString()) / "console",
        .usbScanner = std::make_shared<hwio::test::FakeUsbProbeScanner>()});
    SessionOptions options;
    options.profile = hwio::device::ProfileRegistry::find("sticker");
    options.targetId = "app";
    options.attachRtt = false;
    options.wakeWindow = hwio::device::maxWakeWindow + 1s;
    const auto session = DeviceSession::open(
        registry, hwio::jlink::LibraryLocation{.path = fs::path(HWIO_FAKE_JLINK_LIBRARY)}, options);
    ASSERT_FALSE(session);
    EXPECT_EQ(session.error().code, ErrorCode::UsageInvalidArgument);
}

} // namespace
