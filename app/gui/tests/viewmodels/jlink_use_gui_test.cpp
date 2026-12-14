// "J-Link off" in the GUI (plan/features/0078-first-start-jlink-question.md, steps 5-7; ADR-0507):
// the transport of a new tab (Bluetooth, NFC, else J-Link with the D16 empty state),
// setTransport("jlink") refused, the Flash page hidden on local tabs, a J-Link tab keeping its
// J-Link items (D17, R1, MCP `connect`, D14), the Settings sections and their reveal (D13), the
// Settings switch with D9, and no library load while off (no probe scan, no `jlink-software`
// check) over a start.

#include "gui_test_support.h"
#include "hwio/diag/check.h"
#include "settings_store.h"
#include "startup_check.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/jlink_use_controller.h"
#include "viewmodels/settings_view_model.h"
#include "wizard/setup_wizard.h"
#include "wizard/wizard_view_model.h"
#include "workers/diag_worker.h"
#include "workers/probe_scanner.h"

#include <QObject>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtTypes>

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <optional>
#include <utility>

namespace {

using hwio::gui::AppViewModel;
using hwio::gui::DeviceTabViewModel;
using hwio::gui::JLinkUseController;
using hwio::gui::SettingsViewModel;
using hwio::gui::test::spin;
using hwio::gui::test::waitFor;

class JLinkUseGuiTest : public hwio::gui::test::GuiTest {
protected:
    void TearDown() override {
        m_app.reset();
        GuiTest::TearDown();
    }

    // Writes the keys into the settings file before the application starts (as a later start).
    void writeSettings(bool jlinkOn) const {
        QSettings raw(QString::fromStdU16String(settingsFile().u16string()), QSettings::IniFormat);
        raw.setValue(QStringLiteral("ui/useJLink"),
                     jlinkOn ? QStringLiteral("on") : QStringLiteral("off"));
        raw.setValue(QStringLiteral("ui/mode"), QStringLiteral("advanced"));
        raw.setValue(QStringLiteral("setup/completedVersion"), QStringLiteral("2.1.0"));
        raw.sync();
    }
    void start(bool jlinkOn) {
        writeSettings(jlinkOn);
        m_app = makeApp();
    }

    [[nodiscard]] AppViewModel& app() { return *m_app; }
    [[nodiscard]] DeviceTabViewModel& tab() { return *m_app->currentTabViewModel(); }
    [[nodiscard]] JLinkUseController& jlink() { return *m_app->jlinkUse(); }
    [[nodiscard]] SettingsViewModel& settings() {
        return *qobject_cast<SettingsViewModel*>(
            m_app->globalPageViewModel(SettingsViewModel::pageId));
    }
    [[nodiscard]] QStringList sectionIds() {
        QStringList ids;
        for (const QVariant& section : settings().sections()) {
            ids.append(section.toMap().value(QStringLiteral("sectionId")).toString());
        }
        return ids;
    }

private:
    std::unique_ptr<AppViewModel> m_app;
};

// A new tab opens on Bluetooth while J-Link is off, even when the last transport was J-Link;
// J-Link cannot be chosen and the Flash page is not in the rail.
TEST_F(JLinkUseGuiTest, OffOpensOnBluetoothAndHidesFlash) {
    start(false);
    ASSERT_FALSE(jlink().enabled());
    ASSERT_TRUE(tab().bluetoothAvailable());
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
    EXPECT_EQ(tab().defaultLocalTransport(), QStringLiteral("ble"));
    EXPECT_FALSE(tab().jlinkAvailable());
    tab().setTransport(QStringLiteral("jlink")); // refused
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
    EXPECT_FALSE(tab().pageAvailable(QStringLiteral("flash")));
    EXPECT_TRUE(tab().pageAvailable(QStringLiteral("console")));
    EXPECT_EQ(app().settingsStore()->value(QStringLiteral("ui/lastTransport")).toString(),
              QStringLiteral("jlink")); // not changed by the default

    // Turned on: the J-Link view, the [J-Link] button and Flash are back; the tab stays where it
    // is until the user switches.
    QSignalSpy available(&tab(), &DeviceTabViewModel::jlinkAvailableChanged);
    jlink().setEnabled(true);
    EXPECT_GE(available.count(), 1);
    EXPECT_TRUE(tab().jlinkAvailable());
    EXPECT_TRUE(tab().pageAvailable(QStringLiteral("flash")));
    tab().setTransport(QStringLiteral("jlink"));
    EXPECT_EQ(tab().transport(), QStringLiteral("jlink"));

    // Turned off while choosing on the J-Link view: the tab moves to Bluetooth.
    jlink().setEnabled(false);
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
    EXPECT_FALSE(tab().jlinkAvailable());
}

// D16 (R2): no Bluetooth and no NFC in the application - the tab stays on J-Link, without the
// J-Link view (Choose device shows the empty state with [Turn on J-Link]).
TEST_F(JLinkUseGuiTest, NoRadiosLeavesTheEmptyState) {
    bool enabled = false;
    hwio::gui::TabContext context;
    context.jlinkEnabled = [&enabled] { return enabled; };
    DeviceTabViewModel bare(std::move(context), nullptr);
    EXPECT_EQ(bare.transport(), QStringLiteral("jlink"));
    EXPECT_EQ(bare.defaultLocalTransport(), QStringLiteral("jlink"));
    EXPECT_FALSE(bare.jlinkAvailable());
    enabled = true;
    bare.onJLinkUseChanged();
    EXPECT_TRUE(bare.jlinkAvailable());

    // Without the hook (tests that build their own context): on.
    DeviceTabViewModel plain(hwio::gui::TabContext{}, nullptr);
    EXPECT_TRUE(plain.jlinkEnabled());
    EXPECT_TRUE(plain.jlinkAvailable());
}

// R1: "Update firmware over J-Link…" opens a J-Link tab that keeps its J-Link view while off.
TEST_F(JLinkUseGuiTest, UpdateOverJLinkKeepsTheJLinkView) {
    start(false);
    ASSERT_TRUE(tab().chooseJLinkDevice(QStringLiteral("chester")));
    EXPECT_EQ(tab().transport(), QStringLiteral("jlink"));
    EXPECT_TRUE(tab().jlinkAvailable());
    EXPECT_TRUE(tab().pageAvailable(QStringLiteral("flash")));
    // Switched to Bluetooth by the user: J-Link is gone from this tab too.
    tab().setTransport(QStringLiteral("ble"));
    EXPECT_FALSE(tab().jlinkAvailable());
    tab().setTransport(QStringLiteral("jlink"));
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
    // The kept view ended with the switch: on, J-Link view, off -> back to Bluetooth.
    jlink().setEnabled(true);
    tab().setTransport(QStringLiteral("jlink"));
    jlink().setEnabled(false);
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
}

// D17, D14: a J-Link tab (opened by the probe picker before the switch-off, or by MCP `connect`)
// keeps Flash and "Choose another probe" until it chooses another device.
TEST_F(JLinkUseGuiTest, AJLinkTabKeepsItsItemsUntilItChoosesAnotherDevice) {
    start(true);
    ASSERT_TRUE(tab().configure(QStringLiteral("chester"), QStringLiteral("app"), 801000001,
                                QStringLiteral("Test Probe")));
    jlink().setEnabled(false);
    EXPECT_EQ(tab().transport(), QStringLiteral("jlink"));
    EXPECT_TRUE(tab().jlinkAvailable());
    EXPECT_TRUE(tab().pageAvailable(QStringLiteral("flash")));
    tab().chooseAnotherDevice();
    EXPECT_TRUE(tab().choosing());
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
    EXPECT_FALSE(tab().pageAvailable(QStringLiteral("flash")));

    // configure() is unchanged while off (MCP `connect`, D14).
    ASSERT_TRUE(tab().configure(QStringLiteral("chester"), QStringLiteral("app"), 801000002,
                                QStringLiteral("Test Probe 2")));
    EXPECT_EQ(tab().transport(), QStringLiteral("jlink"));
    EXPECT_TRUE(tab().pageAvailable(QStringLiteral("flash")));
}

// D13, D17: a J-Link wizard (connect, flash) that chooses another probe keeps the J-Link view
// while off (the wizard owns the choice); the user leaving the device moves the tab to Bluetooth.
TEST_F(JLinkUseGuiTest, AWizardChoosingAnotherProbeKeepsTheJLinkView) {
    start(true);
    ASSERT_TRUE(tab().configure(QStringLiteral("chester"), QStringLiteral("app"), 801000001,
                                QStringLiteral("Test Probe")));
    jlink().setEnabled(false);
    tab().chooseAnotherProbeForWizard();
    EXPECT_TRUE(tab().choosing());
    EXPECT_EQ(tab().transport(), QStringLiteral("jlink"));
    EXPECT_TRUE(tab().jlinkAvailable());
    jlink().setEnabled(true);
    jlink().setEnabled(false); // a kept J-Link view stays
    EXPECT_EQ(tab().transport(), QStringLiteral("jlink"));
    tab().chooseAnotherDevice();
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
    EXPECT_FALSE(tab().jlinkAvailable());
}

// D17: only a J-Link tab moves to the default transport when it chooses another device; an NFC
// (STICKER) tab's [Choose another device] stays on NFC while J-Link is off.
TEST_F(JLinkUseGuiTest, AnNfcTabChoosingAnotherDeviceStaysOnNfc) {
    start(false);
    ASSERT_EQ(tab().defaultLocalTransport(), QStringLiteral("ble"));
    tab().setTransport(DeviceTabViewModel::nfcTransport());
    ASSERT_EQ(tab().transport(), DeviceTabViewModel::nfcTransport());
    tab().chooseAnotherDevice();
    EXPECT_TRUE(tab().choosing());
    EXPECT_EQ(tab().transport(), DeviceTabViewModel::nfcTransport());
    tab().discardAndChooseAnotherDevice();
    EXPECT_EQ(tab().transport(), DeviceTabViewModel::nfcTransport());
}

// D11, D20: the J-Link and nRF Util sections are hidden while off, in every mode; an error or a
// guide reveals one for this visit (D13, ADR-0361) with its reason.
TEST_F(JLinkUseGuiTest, SettingsSectionsFollowJLinkUse) {
    start(true);
    EXPECT_TRUE(sectionIds().contains(QStringLiteral("jlink")));
    EXPECT_TRUE(sectionIds().contains(QStringLiteral("nrfutil")));
    EXPECT_TRUE(settings().useJLink());
    QSignalSpy sections(&settings(), &SettingsViewModel::sectionsChanged);
    settings().setUseJLink(false);
    EXPECT_FALSE(jlink().enabled());
    EXPECT_FALSE(settings().useJLink());
    EXPECT_GE(sections.count(), 1);
    EXPECT_FALSE(sectionIds().contains(QStringLiteral("jlink")));
    EXPECT_FALSE(sectionIds().contains(QStringLiteral("nrfutil")));
    EXPECT_TRUE(sectionIds().contains(QStringLiteral("general")));

    app().openSettings(QStringLiteral("jlink"));
    ASSERT_TRUE(sectionIds().contains(QStringLiteral("jlink")));
    for (const QVariant& section : settings().sections()) {
        const QVariantMap map = section.toMap();
        if (map.value(QStringLiteral("sectionId")) == QStringLiteral("jlink")) {
            EXPECT_TRUE(map.value(QStringLiteral("revealed")).toBool());
            EXPECT_TRUE(map.value(QStringLiteral("revealedForJLink")).toBool());
        }
    }
    app().closeSettings(); // leaving Settings hides it again
    EXPECT_FALSE(sectionIds().contains(QStringLiteral("jlink")));
}

// D9: the switch turned on without J-Link Software opens the setup wizard at the J-Link Software
// step; with it, only turns on.
TEST_F(JLinkUseGuiTest, SwitchOnWithoutSoftwareOpensTheSetupAtTheJLinkStep) {
    setJLinkSoftwarePresent(true);
    start(false);
    settings().setUseJLink(true);
    EXPECT_TRUE(jlink().enabled());
    EXPECT_FALSE(app().globalWizard()->isOpen());
    settings().setUseJLink(false);

    setJLinkSoftwarePresent(false);
    settings().setUseJLink(true);
    EXPECT_TRUE(jlink().enabled());
    ASSERT_TRUE(app().globalWizard()->isOpen());
    auto* setup = qobject_cast<hwio::gui::SetupWizard*>(app().globalWizard()->wizard());
    ASSERT_NE(setup, nullptr);
    EXPECT_EQ(setup->stepId(), QStringLiteral("jlink"));
    hwio::gui::test::closeAllWizards(app());
}

// The window-activation observer (D18): windowActivated() is emitted by attachWindow's window
// only; a window that is detached no longer counts.
TEST_F(JLinkUseGuiTest, NoWindowNoActivation) {
    start(false);
    QSignalSpy activated(&app(), &AppViewModel::windowActivated);
    app().attachWindow(nullptr);
    spin(std::chrono::milliseconds(20));
    EXPECT_EQ(activated.count(), 0);
}

// "No library load while off": a start with J-Link off runs no `jlink-software` check and the probe
// scanner does not scan while no J-Link view is shown (the Choose device visit is covered by
// tst_jlink_use.qml, which renders the page).
TEST_F(JLinkUseGuiTest, NoLibraryLoadWhileOff) {
    start(false);
    int scans = 0;
    QObject::connect(&app().probeScanner(), &hwio::gui::ProbeScanner::scanned, &app(),
                     [&scans] { ++scans; });
    int jlinkChecks = 0;
    QObject::connect(&app().diagWorker(), &hwio::gui::DiagWorker::checkProgress, &app(),
                     [&jlinkChecks](quint64, const hwio::diag::CheckResult& result) {
                         jlinkChecks += result.id == "jlink-software" ? 1 : 0;
                     });
    hwio::gui::StartupCheck check(app(), nullptr);
    check.run();
    ASSERT_TRUE(check.decision().has_value());
    EXPECT_EQ(check.decision(), std::optional(hwio::gui::StartupCheck::Decision::None));
    app().newTab(); // another Choose device tab
    EXPECT_EQ(tab().transport(), QStringLiteral("ble"));
    EXPECT_FALSE(tab().picker()->active());
    spin(std::chrono::milliseconds(700)); // > 3 scan intervals
    EXPECT_EQ(scans, 0);
    EXPECT_EQ(jlinkChecks, 0);
    // Positive control: turned on with the J-Link view shown, the scanner scans.
    jlink().setEnabled(true);
    tab().setTransport(QStringLiteral("jlink"));
    tab().picker()->setActive(true);
    EXPECT_TRUE(waitFor([&scans] { return scans > 0; }));
    tab().picker()->setActive(false);
}

} // namespace
