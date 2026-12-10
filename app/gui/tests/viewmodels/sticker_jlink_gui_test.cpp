// Plan 0058 Phase C (C1-C3, C5, C6; ADR-0405, ADR-0407, ADR-0408, ADR-0410, ADR-0454): the J-Link
// STICKER tab in the GUI against the fake J-Link library's STM32WL model (a STICKER with 16 bytes
// of identity in `storage`). The Flash card (one "STICKER firmware" card with the prepared release,
// the Expert-mode alternatives, the identity sentence, the 1.4 docs link and no "Erase the whole
// chip first"), the wake window (WaitingForWake with the countdown, Cancel) and the result hint,
// the maintenance actions per user mode (every invokable is called in every mode and the
// fake's `storage` is read back: no path erases it in Basic or Advanced mode; in Expert mode only
// the typed confirmation does), no Unlock for the unverified STM32WL family, and no remote sharing
// of the tab.
//
// No network: the prepared firmware comes from a local HTTP fixture (test-only
// HWIO_DESIGNATED_URL / HWIO_DESIGNATED_SHA256, set before the application exists and checked
// through the fixture's request count); the tests skip without HWIO_TEST_OVERRIDES.

#include "gui_test_support.h"
#include "hex_builder.h"
#include "http_fixture.h"
#include "hwio/core/result.h"
#include "hwio/device/device_session.h"
#include "hwio/device/operation.h"
#include "hwio/firmware/firmware_image.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/firmware_source_view_model.h"
#include "viewmodels/flash_view_model.h"
#include "viewmodels/remote_share_view_model.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QIODevice>
#include <QMetaObject>
#include <QObject>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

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
using hwio::firmware::FirmwareImage;
using hwio::firmware::Segment;
using hwio::gui::AppViewModel;
using hwio::gui::DeviceTabViewModel;
using hwio::gui::FirmwareSourceViewModel;
using hwio::gui::FlashViewModel;
using hwio::gui::test::waitFor;

constexpr std::uint32_t storage = 0x0803C000;
// 16 bytes of the STICKER's identity in `storage` (no real key).
constexpr const char* storageHex = "5354494b4552000102030405060708ff";

class StickerJLinkGui : public hwio::gui::test::GuiTest {
protected:
    void SetUp() override {
        GuiTest::SetUp();
#ifndef HWIO_TEST_OVERRIDES
        GTEST_SKIP() << "needs HWIO_TEST_OVERRIDES (HWIO_DESIGNATED_URL: no download from GitHub)";
#endif
        // The prepared firmware of every test: a small release image from the local fixture,
        // never github.com (the tests count the fixture's requests).
        ASSERT_TRUE(m_http.listening());
        std::vector<Segment> segments;
        segments.push_back(
            Segment{.address = 0x08000000, .data = std::vector<std::byte>(64, std::byte{0x3C})});
        // Unique bytes after them: never in the firmware cache of an earlier run.
        std::vector<std::byte> tail;
        for (const char c : QUuid::createUuid().toRfc4122()) {
            tail.push_back(static_cast<std::byte>(c));
        }
        segments.push_back(Segment{.address = 0x08000040, .data = std::move(tail)});
        const auto image = FirmwareImage::fromSegments(std::move(segments));
        ASSERT_TRUE(image);
        const QByteArray hex = QByteArray::fromStdString(hwio::firmware::test::toHex(*image));
        m_http.set(QStringLiteral("/chester/sticker.hex"),
                   hwio::firmware::test::HttpFixture::Response::ok(hex));
        qputenv("HWIO_DESIGNATED_URL",
                (m_http.baseUrl() + QStringLiteral("/sticker.hex")).toUtf8());
        qputenv("HWIO_DESIGNATED_SHA256",
                QCryptographicHash::hash(hex, QCryptographicHash::Sha256).toHex());
    }
    void TearDown() override {
        m_app.reset();
        qunsetenv("HWIO_DESIGNATED_URL");
        qunsetenv("HWIO_DESIGNATED_SHA256");
        GuiTest::TearDown();
    }

    // A debug STICKER (RTT console) on probe 801000001; `extra` extends the chip object.
    void start(int rdp = 0, const std::string& extra = "",
               const QString& mode = QStringLiteral("advanced")) {
        m_scenario = std::format(
            R"({{"libraryVersion": 81000, "probes": [{{"serialNumber": 801000001,
                "product": "Test Probe", "firmware": "J-Link V11 compiled Sep 21 2023 10:38:43",
                "rtt": {{"output": [{{"atMs": 0, "buffer": 0, "text": "booted\n"}}]}},
                "chip": {{"family": "stm32wl", "rdp": {},
                         "memory": [{{"address": {}, "hex": "{}"}},
                                    {{"address": 134217728, "hex": "0102030405060708"}}]{}}}}}]}})",
            rdp, storage, storageHex, extra);
        useScenario(m_scenario.c_str());
        m_app = makeApp();
        setMode(mode);
        ASSERT_TRUE(tab().configure(QStringLiteral("sticker"), QStringLiteral("app"), 801000001,
                                    QStringLiteral("Test Probe")));
    }
    void setMode(const QString& mode) {
        ASSERT_TRUE(m_app->settingsStore()->setValue(QStringLiteral("ui/mode"), mode));
    }

    [[nodiscard]] DeviceTabViewModel& tab() { return *m_app->currentTabViewModel(); }
    [[nodiscard]] FlashViewModel& flash() {
        return *qobject_cast<FlashViewModel*>(tab().pageViewModel(FlashViewModel::pageId));
    }
    [[nodiscard]] FirmwareSourceViewModel& source() { return *flash().source(); }

    [[nodiscard]] bool finished() {
        return waitFor(
            [this] {
                const int state = flash().opState();
                return state == FlashViewModel::Succeeded || state == FlashViewModel::Failed ||
                       state == FlashViewModel::Cancelled;
            },
            std::chrono::seconds(60));
    }

    // Reads target memory through the tab's session (opened when needed).
    [[nodiscard]] std::vector<std::byte> read(std::uint32_t address, std::size_t size) {
        if (!tab().ensureSession()) {
            return {};
        }
        hwio::device::DeviceSession* session = tab().session();
        if (session == nullptr) {
            return {};
        }
        std::optional<hwio::device::OperationResult> result;
        const QMetaObject::Connection connection = QObject::connect(
            session, &hwio::device::DeviceSession::operationFinished, session,
            [&result](hwio::device::OperationId, const hwio::device::OperationResult& done) {
                result = done;
            });
        // A just-opened session may still be busy connecting (internal.busy): try again.
        const bool started =
            waitFor([&] { return static_cast<bool>(session->readMemory("app", address, size)); },
                    std::chrono::seconds(20));
        const bool done = started && waitFor([&] { return result.has_value(); });
        QObject::disconnect(connection);
        if (!done || !result.has_value() || !result->status) {
            return {};
        }
        return result->data;
    }
    [[nodiscard]] static std::vector<std::byte> bytes(const char* hex) {
        const QByteArray raw = QByteArray::fromHex(hex);
        std::vector<std::byte> out;
        for (const char c : raw) {
            out.push_back(static_cast<std::byte>(c));
        }
        return out;
    }
    [[nodiscard]] bool storageKept() { return read(storage, 16) == bytes(storageHex); }

    [[nodiscard]] bool prepared() {
        source().prepareDesignated();
        return waitFor([this] {
            return source().designatedState() == FirmwareSourceViewModel::DesignatedReady ||
                   source().designatedState() == FirmwareSourceViewModel::DesignatedFailed;
        });
    }

    // The local HTTP fixture that serves the prepared firmware.
    [[nodiscard]] hwio::firmware::test::HttpFixture& http() { return m_http; }

private:
    hwio::firmware::test::HttpFixture m_http;
    std::string m_scenario;
    std::unique_ptr<AppViewModel> m_app;
};

// C1 / C2: one card "STICKER firmware" with the prepared release (recommended), the identity
// sentence and the docs link; no "Erase the whole chip first", no data EEPROM option; the Expert
// alternatives only in Expert mode.
TEST_F(StickerJLinkGui, FlashCardOffersThePreparedFirmware) {
    start();
    const QVariantList kinds = flash().kinds();
    ASSERT_EQ(kinds.size(), 1);
    EXPECT_EQ(kinds.front().toMap().value(QStringLiteral("title")).toString(),
              QStringLiteral("STICKER firmware"));
    EXPECT_EQ(flash().kind(), FirmwareSourceViewModel::Stm32Firmware);
    EXPECT_TRUE(flash().stm32());
    EXPECT_FALSE(flash().eraseChipAvailable());
    EXPECT_FALSE(flash().keepEepromAvailable());
    flash().setEraseChip(true);
    EXPECT_FALSE(flash().eraseChip());
    EXPECT_EQ(
        flash().identityNote(),
        QStringLiteral("Flashing keeps the serial number, keys and configuration of the STICKER."));
    EXPECT_EQ(flash().updateGuideText(), QStringLiteral("Updating from firmware 1.4?"));
    EXPECT_TRUE(flash().updateGuideUrl().toString().startsWith(
        QStringLiteral("https://github.com/hardwario/monitor/blob/")));
    // The checklist of the page "Updating STICKER firmware" (docs step of plan 0058 C5).
    EXPECT_TRUE(flash().updateGuideUrl().toString().endsWith(
        QStringLiteral("/docs/en/sticker-firmware.md#updating-from-firmware-1-4")));
    EXPECT_TRUE(source().designatedAvailable());
    EXPECT_TRUE(source().designatedActive());
    EXPECT_EQ(source().designatedTitle(), QStringLiteral("STICKER 2.0.0 (recommended)"));
    EXPECT_TRUE(source().designatedChoices().isEmpty()); // Advanced mode: no alternatives
    source().setDesignatedChoice(1);
    EXPECT_EQ(source().designatedChoice(), 0);
    // Nothing is downloaded before the card is shown.
    EXPECT_EQ(http().requests(QStringLiteral("/chester/sticker.hex")), 0);
    EXPECT_FALSE(flash().canFlash());
    EXPECT_EQ(flash().cannotFlashReason(),
              QStringLiteral("The prepared firmware is not downloaded yet"));

    // Expert mode (D7): the debug and provisioning images as well.
    setMode(QStringLiteral("expert"));
    const QVariantList choices = source().designatedChoices();
    ASSERT_EQ(choices.size(), 3);
    EXPECT_EQ(choices.at(0).toMap().value(QStringLiteral("title")).toString(),
              QStringLiteral("STICKER 2.0.0 (recommended)"));
    EXPECT_EQ(choices.at(1).toMap().value(QStringLiteral("title")).toString(),
              QStringLiteral("STICKER debug 2.0.0"));
    EXPECT_EQ(choices.at(2).toMap().value(QStringLiteral("title")).toString(),
              QStringLiteral("STICKER provisioning 2.0.0"));
    source().setDesignatedChoice(2);
    EXPECT_EQ(source().designatedChoice(), 2);
    EXPECT_EQ(source().sourceName(), QStringLiteral("STICKER provisioning 2.0.0"));
    // Back to Advanced mode: the alternative is not kept.
    setMode(QStringLiteral("advanced"));
    EXPECT_EQ(source().designatedChoice(), 0);
    EXPECT_TRUE(source().designatedChoices().isEmpty());

    // "Use your own file…".
    source().setLteSource(FirmwareSourceViewModel::OwnFile);
    EXPECT_FALSE(source().designatedActive());
    EXPECT_EQ(flash().cannotFlashReason(), QStringLiteral("Choose a firmware file"));
}

// C2 (ADR-0410): a release STICKER asleep in Stop2 - the flash waits in WaitingForWake with the
// instruction and the countdown, flashes as soon as the chip answers, keeps `storage` and ends with
// the hint to disconnect the probe.
TEST_F(StickerJLinkGui, FlashWaitsForTheStickerToWake) {
    start(0, R"(, "asleepUntilMs": 10000)");
    ASSERT_TRUE(prepared());
    ASSERT_EQ(source().designatedState(), FirmwareSourceViewModel::DesignatedReady)
        << source().designatedError().detail().toStdString();
    EXPECT_GE(http().requests(QStringLiteral("/chester/sticker.hex")), 1);
    ASSERT_TRUE(flash().canFlash()) << flash().cannotFlashReason().toStdString();
    flash().flash();
    ASSERT_TRUE(waitFor(
        [this] { return flash().waitingForWake() || flash().opState() != FlashViewModel::Running; },
        std::chrono::seconds(30)));
    ASSERT_TRUE(flash().waitingForWake()) << flash().error().detail().toStdString();
    EXPECT_EQ(flash().wakeText(),
              QStringLiteral("The STICKER is asleep. Remove the battery and insert it again — "
                             "Monitor keeps trying for 60 seconds."));
    EXPECT_TRUE(flash().wakeCountdownText().startsWith(QStringLiteral("Still trying for ")));
    EXPECT_TRUE(flash().cancelAvailable());
    ASSERT_TRUE(finished());
    ASSERT_EQ(flash().opState(), FlashViewModel::Succeeded)
        << flash().error().detail().toStdString();
    EXPECT_EQ(flash().resultText(), QStringLiteral("STICKER flashed with 2.0.0."));
    EXPECT_EQ(flash().resultHintText(),
              QStringLiteral("Disconnect the J-Link and reinsert the battery: with the probe "
                             "attached the STICKER cannot sleep and drains its battery."));
    flash().dismissResult();
    EXPECT_TRUE(storageKept());
    EXPECT_EQ(read(0x08000000, 4), std::vector<std::byte>(4, std::byte{0x3C}));
}

// ADR-0410: Cancel in the wake window ends the operation (the chip never answers).
TEST_F(StickerJLinkGui, CancelInTheWakeWindow) {
    start(0, R"(, "asleepUntilMs": 600000)");
    flash().reset(false);
    ASSERT_TRUE(waitFor(
        [this] { return flash().waitingForWake() || flash().opState() != FlashViewModel::Running; },
        std::chrono::seconds(30)));
    ASSERT_TRUE(flash().waitingForWake()) << flash().error().detail().toStdString();
    ASSERT_TRUE(flash().cancelAvailable()); // also of a reset
    flash().cancel();
    ASSERT_TRUE(finished());
    EXPECT_EQ(flash().opState(), FlashViewModel::Cancelled);
}

// C3 (ADR-0407, D10, D11): the maintenance actions per user mode. Every destructive invokable is
// called in every mode; `storage` is read back after each.
TEST_F(StickerJLinkGui, MaintenanceActionsPerMode) {
    start(0, "", QStringLiteral("basic"));
    QSignalSpy confirmations(&flash(), &FlashViewModel::confirmationRequested);
    struct Expected {
        const char* mode;
        bool eraseCode;
        bool eraseAll;
    };
    for (const Expected expected :
         {Expected{.mode = "basic", .eraseCode = false, .eraseAll = false},
          Expected{.mode = "advanced", .eraseCode = true, .eraseAll = false},
          Expected{.mode = "expert", .eraseCode = true, .eraseAll = true}}) {
        SCOPED_TRACE(expected.mode);
        setMode(QString::fromLatin1(expected.mode));
        EXPECT_TRUE(flash().resetAvailable());
        EXPECT_FALSE(flash().resetHaltAvailable());
        EXPECT_EQ(flash().eraseCodeAvailable(), expected.eraseCode);
        EXPECT_EQ(flash().eraseAllAvailable(), expected.eraseAll);
        EXPECT_FALSE(flash().recoverAvailable()); // ADR-0454: the STM32WL unlock is not verified
        EXPECT_TRUE(flash().maintenanceTargets().size() <= 1);
        EXPECT_EQ(flash().eraseCodeText(), QStringLiteral("Erase firmware (keeps identity)"));
        EXPECT_EQ(flash().eraseAllText(), QStringLiteral("Erase everything (factory-blank)…"));
        // Without the typed confirmation nothing erases the whole chip, in any mode.
        flash().eraseAll();
        flash().recover();
        flash().requestConfirmation(true); // Unlock: never offered
        flash().confirm(QStringLiteral("erase"));
        EXPECT_EQ(flash().opState(), FlashViewModel::Idle);
        if (!expected.eraseAll) {
            const auto before = confirmations.count();
            flash().requestConfirmation(false);
            EXPECT_EQ(confirmations.count(), before);
            flash().confirm(QStringLiteral("erase"));
            EXPECT_EQ(flash().opState(), FlashViewModel::Idle);
        }
        flash().setEraseChip(true);
        EXPECT_FALSE(flash().eraseChip());
        EXPECT_TRUE(storageKept());
    }

    // Expert: the typed confirmation names what is lost and is never pre-filled.
    flash().requestConfirmation(false);
    ASSERT_EQ(confirmations.count(), 1);
    const QVariantMap confirmation = flash().confirmation();
    EXPECT_EQ(confirmation.value(QStringLiteral("title")).toString(),
              QStringLiteral("Erase everything on the STICKER?"));
    EXPECT_EQ(confirmation.value(QStringLiteral("items")).toStringList(),
              (QStringList{QStringLiteral("Serial number"), QStringLiteral("Secret key"),
                           QStringLiteral("Claim token"), QStringLiteral("LoRaWAN keys"),
                           QStringLiteral("Configuration"), QStringLiteral("Firmware")}));
    EXPECT_EQ(confirmation.value(QStringLiteral("confirmWord")).toString(),
              QStringLiteral("erase"));
    EXPECT_EQ(confirmation.value(QStringLiteral("confirmPrompt")).toString(),
              QStringLiteral("Type “erase” to confirm."));
    EXPECT_FALSE(flash().confirmationAccepts(QString()));
    EXPECT_FALSE(flash().confirmationAccepts(QStringLiteral("eras")));
    EXPECT_TRUE(flash().confirmationAccepts(QStringLiteral(" Erase ")));
    flash().confirm(QString());
    flash().confirm(QStringLiteral("yes"));
    EXPECT_EQ(flash().opState(), FlashViewModel::Idle);
    EXPECT_TRUE(storageKept());

    // Advanced and Expert: "Erase firmware (keeps identity)" erases the code, keeps `storage`.
    flash().eraseCode();
    ASSERT_TRUE(finished());
    ASSERT_EQ(flash().opState(), FlashViewModel::Succeeded)
        << flash().error().detail().toStdString();
    EXPECT_EQ(flash().resultText(), QStringLiteral("The firmware of the STICKER was erased; its "
                                                   "serial number, keys and configuration were "
                                                   "kept."));
    flash().dismissResult();
    EXPECT_TRUE(storageKept());
    EXPECT_EQ(read(0x08000000, 8), std::vector<std::byte>(8, std::byte{0xFF}));

    // The typed word runs it: the STICKER is factory-blank.
    flash().confirm(QStringLiteral("erase"));
    ASSERT_TRUE(finished());
    ASSERT_EQ(flash().opState(), FlashViewModel::Succeeded)
        << flash().error().detail().toStdString();
    EXPECT_EQ(flash().resultText(),
              QStringLiteral("Everything on the STICKER was erased; it is factory-blank now."));
    flash().dismissResult();
    EXPECT_EQ(read(storage, 16), std::vector<std::byte>(16, std::byte{0xFF}));
}

// C6 (ADR-0454): an RDP 1 STICKER - target.protected says the unlock is not available yet; no
// Unlock action, not even in Expert mode or through the target.protected hand-off.
TEST_F(StickerJLinkGui, NoUnlockForTheUnverifiedFamily) {
    start(1, "", QStringLiteral("expert"));
    source().setLteSource(FirmwareSourceViewModel::OwnFile);
    std::vector<Segment> segments;
    segments.push_back(
        Segment{.address = 0x08000000, .data = std::vector<std::byte>(16, std::byte{0x11})});
    const fs::path path = root() / "own.hex";
    QFile file(QString::fromStdString(path.string()));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QByteArray::fromStdString(
        hwio::firmware::test::toHex(*FirmwareImage::fromSegments(std::move(segments)))));
    file.close();
    source().loadFile(QUrl::fromLocalFile(QString::fromStdString(path.string())));
    ASSERT_TRUE(waitFor([this] { return flash().canFlash(); }))
        << flash().cannotFlashReason().toStdString();
    flash().flash();
    ASSERT_TRUE(finished());
    ASSERT_EQ(flash().opState(), FlashViewModel::Failed);
    EXPECT_EQ(flash().error().code(), QStringLiteral("target.protected"));
    EXPECT_EQ(
        flash().error().suggestion(),
        QStringLiteral("Unlocking this chip is not available yet; contact HARDWARIO support."));
    EXPECT_TRUE(flash().errorCustomActionText().isEmpty());
    QSignalSpy confirmations(&flash(), &FlashViewModel::confirmationRequested);
    flash().triggerCustomAction();
    EXPECT_EQ(confirmations.count(), 0);
    flash().dismissResult();
    flash().revealRecover(QStringLiteral("app"));
    EXPECT_FALSE(flash().recoverAvailable());
    flash().requestConfirmation(true);
    EXPECT_EQ(confirmations.count(), 0);
}

// D5 (decided): the generic STM32WLE5 chip keeps its generic Erase chip (it does not know the chip
// is a STICKER); its Unlock is hidden like the STICKER's (ADR-0454).
TEST_F(StickerJLinkGui, GenericStm32WlChipHasNoUnlock) {
    start();
    ASSERT_TRUE(tab().configure(QStringLiteral("stm32"), QStringLiteral("stm32wle5-256k"),
                                801000001, QStringLiteral("Test Probe")));
    EXPECT_TRUE(flash().eraseAllAvailable());
    EXPECT_EQ(flash().eraseAllText(), QStringLiteral("Erase chip…"));
    EXPECT_FALSE(flash().recoverAvailable());
    EXPECT_TRUE(flash().eraseChipAvailable());
    EXPECT_TRUE(flash().identityNote().isEmpty());
    EXPECT_FALSE(source().designatedAvailable());
}

// Plan 0059 A0 (ADR-0415): a connected J-Link STICKER tab is not offered for sharing.
TEST_F(StickerJLinkGui, ShareIsNotOffered) {
    start();
    tab().connectDevice();
    ASSERT_TRUE(waitFor([this] { return tab().state() == DeviceTabViewModel::Connected; },
                        std::chrono::seconds(20)));
    EXPECT_FALSE(tab().remoteShare()->available());
    tab().remoteShare()->startSharing();
    EXPECT_EQ(tab().remoteShare()->state(), QStringLiteral("none"));
}

} // namespace
