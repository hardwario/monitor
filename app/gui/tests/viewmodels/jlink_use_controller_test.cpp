// JLinkUseController (plan/features/0078-first-start-jlink-question.md, step 2; ADR-0506,
// ADR-0507, ADR-0508): the keys ui/useJLink and ui/offerJLink - missing (not asked, on), on, off,
// an invalid value, storing and reading it after a restart, a read-only settings file (the choice
// applies for this run), turning on without J-Link Software (D9), the auto-detect offer (once per
// run, Not now, Don't ask again) and the ErrorPanel's [Turn on J-Link] rule (D13).

#include "hwio/core/error.h"
#include "hwio/core/settings.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/jlink_use_controller.h"

#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QVariant>

#include <gtest/gtest.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace {

using hwio::ErrorCode;
using hwio::gui::ErrorInfo;
using hwio::gui::JLinkUseController;
using hwio::gui::SettingsStore;
using Source = JLinkUseController::DetectionSource;

class JLinkUseTest : public ::testing::Test {
protected:
    void SetUp() override { ASSERT_TRUE(m_dir.isValid()); }
    void TearDown() override { close(); }

    [[nodiscard]] QString file() const { return m_dir.filePath(QStringLiteral("Monitor.ini")); }

    // Lets `edit` change the file directly (QSettings), then opens the store and the controller.
    void open(const std::function<void(QSettings&)>& edit = {}) {
        close();
        if (edit) {
            QSettings raw(file(), QSettings::IniFormat);
            edit(raw);
            raw.sync();
        }
        std::optional<hwio::Settings> settings;
        if (auto opened = hwio::Settings::openFile(std::filesystem::path(file().toStdU16String()));
            opened) {
            settings.emplace(std::move(*opened));
        }
        m_store = std::make_unique<SettingsStore>(std::move(settings));
        hwio::gui::AppViewModel::registerShellKeys(*m_store);
        // The quick lookup is injected: "found" / "not found" is explicit in every test.
        m_controller = std::make_unique<JLinkUseController>(
            *m_store, [this] { return m_softwarePresent; }, nullptr);
        m_controller->reload();
    }
    void close() {
        m_controller.reset();
        m_store.reset();
    }
    [[nodiscard]] QVariant raw(const QString& key) const {
        const QSettings settings(file(), QSettings::IniFormat);
        return settings.value(key);
    }

    [[nodiscard]] JLinkUseController& controller() { return *m_controller; }
    [[nodiscard]] SettingsStore& store() { return *m_store; }
    void setSoftwarePresent(bool present) { m_softwarePresent = present; }

private:
    QTemporaryDir m_dir;
    bool m_softwarePresent = false;
    std::unique_ptr<SettingsStore> m_store;
    std::unique_ptr<JLinkUseController> m_controller;
};

// Missing key (first start, every upgrade): not asked, J-Link on (D4: Yes is the preselection).
TEST_F(JLinkUseTest, MissingKeyIsOnAndNotAsked) {
    open();
    EXPECT_TRUE(controller().enabled());
    EXPECT_FALSE(controller().asked());
    EXPECT_TRUE(controller().offersEnabled());
    EXPECT_FALSE(controller().offer());
    EXPECT_FALSE(controller().detectionWanted()); // on: nothing to detect
    EXPECT_FALSE(controller().softwarePresent());
    setSoftwarePresent(true);
    EXPECT_TRUE(controller().softwarePresent()); // live, not cached
}

TEST_F(JLinkUseTest, StoredOnAndOff) {
    open(
        [](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("off")); });
    EXPECT_FALSE(controller().enabled());
    EXPECT_TRUE(controller().asked());
    EXPECT_TRUE(controller().detectionWanted());

    open([](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("on")); });
    EXPECT_TRUE(controller().enabled());
    EXPECT_TRUE(controller().asked());
}

// A hand-edited invalid value reads as not asked (the default).
TEST_F(JLinkUseTest, InvalidStoredValue) {
    open([](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("no")); });
    EXPECT_TRUE(controller().enabled());
    EXPECT_FALSE(controller().asked());
}

// Storing writes the key and is kept after a restart; signals once per change.
TEST_F(JLinkUseTest, StoreIsKeptAfterARestart) {
    open();
    QSignalSpy enabled(&controller(), &JLinkUseController::enabledChanged);
    QSignalSpy wanted(&controller(), &JLinkUseController::detectionWantedChanged);
    QSignalSpy needed(&controller(), &JLinkUseController::softwareNeeded);
    ASSERT_TRUE(controller().store(false));
    EXPECT_FALSE(controller().enabled());
    EXPECT_TRUE(controller().asked());
    EXPECT_EQ(enabled.count(), 1);
    EXPECT_EQ(wanted.count(), 0);
    EXPECT_FALSE(controller().detectionWanted()); // ADR-0517: no offer in this run
    close();
    EXPECT_EQ(raw(QStringLiteral("ui/useJLink")).toString(), QStringLiteral("off"));

    open();
    EXPECT_FALSE(controller().enabled());
    EXPECT_TRUE(controller().detectionWanted()); // the next start: offers again
    ASSERT_TRUE(controller().store(true));       // the setup wizard: no D9
    EXPECT_TRUE(controller().enabled());
    EXPECT_EQ(needed.count(), 0);
    close();
    EXPECT_EQ(raw(QStringLiteral("ui/useJLink")).toString(), QStringLiteral("on"));
}

// A write through the store (another view, tests) updates the controller.
TEST_F(JLinkUseTest, FollowsTheStore) {
    open();
    QSignalSpy enabled(&controller(), &JLinkUseController::enabledChanged);
    ASSERT_TRUE(store().setValue(QStringLiteral("ui/useJLink"), QStringLiteral("off")));
    EXPECT_FALSE(controller().enabled());
    EXPECT_EQ(enabled.count(), 1);
    ASSERT_TRUE(store().setValue(QStringLiteral("ui/offerJLink"), false));
    EXPECT_FALSE(controller().offersEnabled());
    EXPECT_FALSE(controller().detectionWanted());
}

// A read-only file (newer schema): the choice applies for this run, writeFailed reports it.
TEST_F(JLinkUseTest, ReadOnlyFileKeepsTheChoiceForThisRun) {
    open([](QSettings& raw) {
        raw.setValue(QStringLiteral("meta/schemaVersion"), hwio::currentSettingsSchema + 1);
    });
    ASSERT_TRUE(store().readOnly());
    EXPECT_TRUE(controller().enabled()); // J-Link on for the run
    QSignalSpy failed(&controller(), &JLinkUseController::writeFailed);
    EXPECT_FALSE(controller().store(false));
    EXPECT_FALSE(controller().enabled());
    EXPECT_TRUE(controller().asked());
    ASSERT_EQ(failed.count(), 1);
    EXPECT_FALSE(failed.at(0).at(0).toString().isEmpty());

    controller().dismissOffer(true); // [Don't ask again]: also for this run only
    EXPECT_FALSE(controller().offersEnabled());
    EXPECT_EQ(failed.count(), 2);
}

// D9: the user turns it on; J-Link Software not found → softwareNeeded (the setup wizard opens).
TEST_F(JLinkUseTest, TurnOnWithoutSoftwareAsksForTheSetup) {
    open(
        [](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("off")); });
    QSignalSpy needed(&controller(), &JLinkUseController::softwareNeeded);
    controller().turnOn();
    EXPECT_TRUE(controller().enabled());
    EXPECT_EQ(needed.count(), 1);
    controller().turnOn(); // already on: nothing
    EXPECT_EQ(needed.count(), 1);

    controller().setEnabled(false);
    EXPECT_FALSE(controller().enabled());
    setSoftwarePresent(true);
    controller().turnOn();
    EXPECT_TRUE(controller().enabled());
    EXPECT_EQ(needed.count(), 1); // found: only turned on
}

// D18 / D19: one offer per run while off and offers are on.
TEST_F(JLinkUseTest, OfferOncePerRun) {
    open(); // missing key = on: no offer
    controller().reportDetected(Source::UsbDevice);
    EXPECT_FALSE(controller().offer());

    open(
        [](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("off")); });
    QSignalSpy offer(&controller(), &JLinkUseController::offerChanged);
    QSignalSpy wanted(&controller(), &JLinkUseController::detectionWantedChanged);
    controller().reportDetected(Source::Software);
    EXPECT_TRUE(controller().offer());
    EXPECT_EQ(controller().offerText(),
              QStringLiteral("J-Link Software is installed. Turn on J-Link support?"));
    EXPECT_FALSE(controller().detectionWanted()); // the watcher may stop
    EXPECT_EQ(wanted.count(), 1);
    controller().reportDetected(Source::UsbDevice); // coalesced: the first offer stays
    EXPECT_EQ(offer.count(), 1);

    // [Not now]: hidden, no other offer until the next start; nothing stored.
    controller().dismissOffer(false);
    EXPECT_FALSE(controller().offer());
    EXPECT_TRUE(controller().offersEnabled());
    controller().reportDetected(Source::UsbDevice);
    EXPECT_FALSE(controller().offer());
    close();
    EXPECT_FALSE(raw(QStringLiteral("ui/offerJLink")).isValid());

    // The next start: offered again (a probe this time).
    open();
    EXPECT_TRUE(controller().detectionWanted());
    controller().reportDetected(Source::UsbDevice);
    EXPECT_EQ(controller().offerText(),
              QStringLiteral("A J-Link probe is connected. Turn on J-Link support?"));
}

// ADR-0517: turning J-Link off hides the offer for the rest of the run, even when J-Link Software
// is found or a probe is plugged in; the next start offers again.
TEST_F(JLinkUseTest, TurningOffHidesTheOfferForTheRun) {
    open(); // missing key = on
    controller().setEnabled(false);
    EXPECT_FALSE(controller().enabled());
    EXPECT_FALSE(controller().detectionWanted());
    controller().reportDetected(Source::Software);
    controller().reportDetected(Source::UsbDevice);
    EXPECT_FALSE(controller().offer());
    EXPECT_TRUE(controller().offersEnabled()); // nothing like "Don't ask again" is stored
    close();
    EXPECT_FALSE(raw(QStringLiteral("ui/offerJLink")).isValid());

    // Turned off again in a run that starts with J-Link off: still hidden for that run.
    open();
    ASSERT_TRUE(controller().detectionWanted());
    controller().setEnabled(true);
    controller().setEnabled(false);
    controller().reportDetected(Source::UsbDevice);
    EXPECT_FALSE(controller().offer());

    // The next start: the existing rules apply again.
    open();
    EXPECT_TRUE(controller().detectionWanted());
    controller().reportDetected(Source::Software);
    EXPECT_TRUE(controller().offer());
}

// [Don't ask again]: ui/offerJLink = false; no offer at later starts.
TEST_F(JLinkUseTest, DontAskAgain) {
    open(
        [](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("off")); });
    controller().reportDetected(Source::UsbDevice);
    ASSERT_TRUE(controller().offer());
    controller().dismissOffer(true);
    EXPECT_FALSE(controller().offer());
    EXPECT_FALSE(controller().offersEnabled());
    EXPECT_FALSE(controller().enabled());
    close();
    EXPECT_FALSE(raw(QStringLiteral("ui/offerJLink")).toBool());
    open();
    EXPECT_FALSE(controller().detectionWanted());
    controller().reportDetected(Source::Software);
    EXPECT_FALSE(controller().offer());
}

// [Turn on]: on, stored, the offer gone; D9 when J-Link Software is missing (a probe only).
TEST_F(JLinkUseTest, AcceptOffer) {
    open(
        [](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("off")); });
    QSignalSpy needed(&controller(), &JLinkUseController::softwareNeeded);
    controller().reportDetected(Source::UsbDevice);
    controller().acceptOffer();
    EXPECT_FALSE(controller().offer());
    EXPECT_TRUE(controller().enabled());
    EXPECT_EQ(needed.count(), 1);
    close();
    EXPECT_EQ(raw(QStringLiteral("ui/useJLink")).toString(), QStringLiteral("on"));
}

// Turned on in another way (Settings) while the banner is shown: the banner goes away.
TEST_F(JLinkUseTest, TurningOnClearsTheOffer) {
    open(
        [](QSettings& raw) { raw.setValue(QStringLiteral("ui/useJLink"), QStringLiteral("off")); });
    controller().reportDetected(Source::Software);
    ASSERT_TRUE(controller().offer());
    controller().setEnabled(true);
    EXPECT_FALSE(controller().offer());
}

// D13: [Turn on J-Link] on an error panel - off, and the error's wizard is J-Link only.
TEST_F(JLinkUseTest, TurnOnForErrors) {
    open();
    const ErrorInfo notFound(hwio::makeError(ErrorCode::DependencyJLinkNotFound));
    ASSERT_EQ(notFound.wizard(), QStringLiteral("first-run-setup"));
    EXPECT_FALSE(controller().offersTurnOnFor(notFound)); // on: never

    ASSERT_TRUE(controller().store(false));
    EXPECT_TRUE(controller().offersTurnOnFor(notFound));
    EXPECT_FALSE(controller().offersTurnOnFor(ErrorInfo()));
    for (const ErrorCode code :
         {ErrorCode::UsbAccessDenied, ErrorCode::DependencyNrfUtilNotFound}) {
        const ErrorInfo error(hwio::makeError(code));
        if (error.wizard() == QStringLiteral("first-run-setup")) {
            EXPECT_TRUE(controller().offersTurnOnFor(error)) << error.code().toStdString();
        }
    }
    // Errors whose wizard is J-Link only (Connect a device, Flash firmware), and others.
    for (const ErrorCode code : {ErrorCode::ProbeNotFound, ErrorCode::FirmwareHexParseError}) {
        const ErrorInfo error(hwio::makeError(code));
        EXPECT_TRUE(controller().offersTurnOnFor(error)) << error.code().toStdString();
    }
    for (const ErrorCode code :
         {ErrorCode::ProbeInUseByOtherProcess, ErrorCode::FirmwareNotFoundInCatalog}) {
        const ErrorInfo error(hwio::makeError(code));
        EXPECT_EQ(controller().offersTurnOnFor(error),
                  error.wizard() == QStringLiteral("flash-firmware") ||
                      error.wizard() == QStringLiteral("connect-device"))
            << error.code().toStdString();
    }
    const ErrorInfo ble(hwio::makeError(ErrorCode::BleAdapterNotFound));
    EXPECT_FALSE(controller().offersTurnOnFor(ble)); // troubleshooting has Bluetooth topics
}

} // namespace
