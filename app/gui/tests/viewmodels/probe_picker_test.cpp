// ProbePickerViewModel with the ProbeScanner worker and the fake J-Link library: rows, firmware
// date, preselection, in use by another tab and by another process (ProbeLock), missing library
// (plan 0004, B3; ADR-0050, ADR-0058). Plan 0035 (ADR-0252): the wizard mode of a picker made by
// AppViewModel::makeProbePicker.

#include "gui_test_support.h"
#include "hwio/device/probe_lock.h"
#include "hwio/hw/jlink/library_locator.h"
#include "lock_holder.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/probe_picker_view_model.h"
#include "wizard/probe_picker_step.h"
#include "wizard/wizard_registry.h"
#include "workers/probe_scanner.h"

#include <QByteArray>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QSignalSpy>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <system_error>

namespace {

using hwio::gui::AppViewModel;
using hwio::gui::DeviceTabViewModel;
using hwio::gui::ProbePickerViewModel;
using hwio::gui::test::spin;
using hwio::gui::test::waitFor;

class ProbePickerTest : public hwio::gui::test::GuiTest {
protected:
    static QVariant role(const ProbePickerViewModel& picker, int row, int role) {
        return picker.data(picker.index(row), role);
    }
    static bool waitForRows(ProbePickerViewModel& picker, int rows) {
        return waitFor([&] { return picker.scanned() && picker.count() == rows; });
    }
};

TEST_F(ProbePickerTest, FirmwareDate) {
    EXPECT_EQ(ProbePickerViewModel::firmwareDate(
                  QStringLiteral("J-Link V11 compiled Sep 21 2023 10:38:43")),
              QStringLiteral("2023-09-21"));
    EXPECT_EQ(ProbePickerViewModel::firmwareDate(QStringLiteral("J-Link compiled Mar  7 2024")),
              QStringLiteral("2024-03-07"));
    EXPECT_TRUE(ProbePickerViewModel::firmwareDate(QStringLiteral("garbage")).isEmpty());
    EXPECT_TRUE(ProbePickerViewModel::firmwareDate(QString()).isEmpty());
}

TEST_F(ProbePickerTest, ListsProbesOnlyWhileActive) {
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    spin(std::chrono::milliseconds(500));
    EXPECT_FALSE(picker.scanned()); // no picker visible: no scan
    picker.setActive(true);
    EXPECT_EQ(app->probeScanner().activeCount(), 1);
    ASSERT_TRUE(waitForRows(picker, 2));
    EXPECT_EQ(role(picker, 0, ProbePickerViewModel::SerialRole).toString(),
              QStringLiteral("801000001"));
    EXPECT_EQ(role(picker, 0, ProbePickerViewModel::ProductRole).toString(),
              QStringLiteral("Test Probe"));
    EXPECT_EQ(role(picker, 0, ProbePickerViewModel::FirmwareRole).toString(),
              QStringLiteral("2023-09-21"));
    EXPECT_EQ(role(picker, 0, ProbePickerViewModel::InUseTabRole).toInt(), -1);
    EXPECT_TRUE(role(picker, 0, ProbePickerViewModel::InUseOtherRole).toString().isEmpty());
    EXPECT_EQ(picker.libraryVersion(), QStringLiteral("8.10"));
    EXPECT_FALSE(picker.libraryError().valid());
    EXPECT_EQ(picker.selectedRow(), -1); // two free probes: nothing preselected
    EXPECT_FALSE(picker.canConnect());
    picker.setActive(false);
    EXPECT_EQ(app->probeScanner().activeCount(), 0);
}

TEST_F(ProbePickerTest, OneFreeProbeIsPreselectedAndConnects) {
    useScenario(R"({"probes": [{"serialNumber": 801000007, "product": "Solo"}]})");
    const auto app = makeApp();
    DeviceTabViewModel& tab = *app->currentTabViewModel();
    ProbePickerViewModel& picker = *tab.picker();
    picker.setActive(true);
    ASSERT_TRUE(waitForRows(picker, 1));
    EXPECT_EQ(picker.selectedRow(), 0);
    ASSERT_TRUE(picker.canConnect());
    picker.connectSelected();
    EXPECT_EQ(tab.probeSerial(), 801000007U);
    EXPECT_EQ(tab.product(), QStringLiteral("Solo"));
    EXPECT_FALSE(picker.active()); // the picker is hidden now
    EXPECT_NE(tab.state(), DeviceTabViewModel::ChoosingDevice);
    ASSERT_TRUE(waitFor([&] { return tab.state() == DeviceTabViewModel::Connected; }));
}

TEST_F(ProbePickerTest, ProbeUsedByAnotherTab) {
    const auto app = makeApp();
    ASSERT_TRUE(app->currentTabViewModel()->configure(QStringLiteral("chester"),
                                                      QStringLiteral("app"), 801000002));
    app->newTab();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    QSignalSpy activate(&picker, &ProbePickerViewModel::tabActivationRequested);
    picker.setActive(true);
    ASSERT_TRUE(waitForRows(picker, 2));
    EXPECT_EQ(role(picker, 1, ProbePickerViewModel::InUseTabRole).toInt(), 1); // "tab 1"
    // The only free probe is preselected.
    EXPECT_EQ(picker.selectedRow(), 0);
    picker.choose(1);
    ASSERT_EQ(activate.count(), 1);
    EXPECT_EQ(activate.at(0).at(0).toInt(), 0);
    EXPECT_EQ(app->currentTab(), 0); // AppViewModel switched to that tab
}

TEST_F(ProbePickerTest, ProbeUsedByAnotherProcess) {
    const auto lockDir = root() / "locks";
    std::filesystem::create_directories(lockDir);
    hwio::device::test::LockHolder holder(
        QString::fromStdU16String((lockDir / "probe-801000001.lock").u16string()));
    ASSERT_TRUE(holder.waitUntilLocked());

    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    picker.setActive(true);
    ASSERT_TRUE(waitForRows(picker, 2));
    const QString other = role(picker, 0, ProbePickerViewModel::InUseOtherRole).toString();
    EXPECT_TRUE(other.contains(QStringLiteral("PID %1").arg(holder.pid()))) << other.toStdString();
    EXPECT_FALSE(role(picker, 0, ProbePickerViewModel::SelectableRole).toBool());
    picker.setSelectedRow(0);           // disabled row
    EXPECT_EQ(picker.selectedRow(), 1); // the other one was preselected as the only free probe
    holder.release();
    picker.refresh();
    ASSERT_TRUE(waitFor([&] {
        return role(picker, 0, ProbePickerViewModel::InUseOtherRole).toString().isEmpty();
    }));
}

TEST_F(ProbePickerTest, OwnLockIsNotAnotherProgram) {
    // Review S8: a lock of this process (a tab that just disconnected) is not "another program".
    auto lock = hwio::device::ProbeLock::acquire(801000001, root() / "locks");
    ASSERT_TRUE(lock) << lock.error().detail;
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    picker.setActive(true);
    ASSERT_TRUE(waitForRows(picker, 2));
    EXPECT_TRUE(role(picker, 0, ProbePickerViewModel::InUseOtherRole).toString().isEmpty());
}

TEST_F(ProbePickerTest, OneLibraryCopyWhileAPickerIsVisible) {
    // Review S4 / ADR-0093: one copy loaded for all scans, unloaded when no picker is visible.
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    hwio::gui::ProbeScanner& scanner = app->probeScanner();
    picker.setActive(true);
    ASSERT_TRUE(waitForRows(picker, 2));
    for (int i = 0; i < 3; ++i) {
        picker.refresh();
        spin(std::chrono::milliseconds(250));
    }
    EXPECT_EQ(scanner.libraryLoads(), 1);
    EXPECT_TRUE(scanner.libraryLoaded());
    const auto copies = [this] {
        std::size_t count = 0;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(root() / "instances", ec), end;
             !ec && it != end; it.increment(ec)) {
            ++count;
        }
        return count;
    };
    EXPECT_EQ(copies(), 1U);
    picker.setActive(false);
    ASSERT_TRUE(waitFor([&] { return !scanner.libraryLoaded(); }));
    EXPECT_EQ(copies(), 0U);
    // Visible again: a new copy.
    picker.setActive(true);
    ASSERT_TRUE(waitFor([&] { return scanner.libraryLoads() == 2; }));
}

TEST_F(ProbePickerTest, AFailedLibraryIsNotLoadedOnEveryTick) {
    // Review S17: a library that cannot be loaded (missing exports) is not copied and loaded again
    // every scan; a Refresh or a changed file retries.
    const std::filesystem::path broken = root() / "broken" / "libjlinkarm.so";
    std::filesystem::create_directories(broken.parent_path());
    std::filesystem::copy_file(HWIO_FAKE_JLINK_INCOMPLETE_LIBRARY, broken);
    qputenv("HWIO_JLINK_LIBRARY", QByteArray(broken.string().c_str()));
    const auto app = makeApp();
    hwio::gui::ProbeScanner& scanner = app->probeScanner();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    picker.setActive(true);
    ASSERT_TRUE(waitFor([&] { return picker.libraryError().valid(); }));
    EXPECT_EQ(picker.libraryError().code(), QStringLiteral("dependency.jlink_load_failed"));
    EXPECT_EQ(scanner.libraryLoadAttempts(), 1);
    const auto sequence = [&scanner] {
        const auto& last = scanner.last();
        return last ? last->sequence : std::uint64_t{0};
    };
    const std::uint64_t first = sequence();
    ASSERT_TRUE(waitFor([&] { return sequence() >= first + 3; }));
    EXPECT_EQ(scanner.libraryLoadAttempts(), 1); // remembered, not loaded again
    EXPECT_TRUE(picker.libraryError().valid());
    picker.refresh();
    ASSERT_TRUE(waitFor([&] { return scanner.libraryLoadAttempts() == 2; }));
    // A changed file is tried again on the periodic scan.
    std::filesystem::last_write_time(broken, std::filesystem::last_write_time(broken) +
                                                 std::chrono::seconds(10));
    ASSERT_TRUE(waitFor([&] { return scanner.libraryLoadAttempts() == 3; }));
    EXPECT_EQ(scanner.libraryLoads(), 0);
}

TEST_F(ProbePickerTest, AnotherLibraryLocationLoadsANewCopy) {
    // Review S22: a location change (setting, environment) replaces the kept copy.
    const auto app = makeApp();
    hwio::gui::ProbeScanner& scanner = app->probeScanner();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    picker.setActive(true);
    ASSERT_TRUE(waitForRows(picker, 2));
    EXPECT_EQ(scanner.libraryLoads(), 1);
    const std::filesystem::path other = root() / "other" / "libjlinkarm.so";
    std::filesystem::create_directories(other.parent_path());
    std::filesystem::copy_file(HWIO_FAKE_JLINK_LIBRARY, other);
    hwio::jlink::LocatorOptions options = app->locatorOptions();
    options.option = other;
    scanner.setLocatorOptions(options);
    ASSERT_TRUE(waitFor([&] { return scanner.libraryLoads() == 2; }));
    ASSERT_TRUE(waitFor([&] {
        const auto& last = scanner.last();
        return last && last->libraryPath == other;
    }));
    EXPECT_TRUE(scanner.libraryLoaded());
    EXPECT_EQ(picker.count(), 2);
}

TEST_F(ProbePickerTest, ARefreshWithoutAPickerUsesAOneShotCopy) {
    // Review S22: no picker visible: the Refresh loads a copy for that scan only.
    const auto app = makeApp();
    hwio::gui::ProbeScanner& scanner = app->probeScanner();
    EXPECT_EQ(scanner.activeCount(), 0);
    scanner.scanNow();
    ASSERT_TRUE(waitFor([&] { return scanner.last().has_value(); }));
    const std::size_t probes = scanner.last() ? scanner.last()->probes.size() : 0;
    EXPECT_EQ(probes, 2U);
    EXPECT_EQ(scanner.libraryLoads(), 1);
    EXPECT_FALSE(scanner.libraryLoaded());
    std::size_t copies = 0;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(root() / "instances", ec), end; !ec && it != end;
         it.increment(ec)) {
        ++copies;
    }
    EXPECT_EQ(copies, 0U);
}

TEST_F(ProbePickerTest, MissingLibrary) {
    qputenv("HWIO_JLINK_LIBRARY", "/nonexistent/libjlinkarm.so");
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    picker.setActive(true);
    ASSERT_TRUE(waitFor([&] { return picker.scanned(); }));
    EXPECT_EQ(picker.count(), 0);
    ASSERT_TRUE(picker.libraryError().valid());
    EXPECT_EQ(picker.libraryError().code(), QStringLiteral("dependency.jlink_not_found"));
}

TEST_F(ProbePickerTest, NoProbes) {
    useScenario(R"({"probes": []})");
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    picker.setActive(true);
    ASSERT_TRUE(waitFor([&] { return picker.scanned(); }));
    EXPECT_EQ(picker.count(), 0);
    EXPECT_FALSE(picker.libraryError().valid());
    EXPECT_EQ(picker.libraryVersion(), QStringLiteral("8.10"));
}

// Plan 0033 (ADR-0233, D1): no target choice for CHESTER (its console target); plan 0039 adds the
// STM32 chip device, so the Device picker is shown.
TEST_F(ProbePickerTest, OneProfileAndTheConsoleTarget) {
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    EXPECT_EQ(picker.profileId(), QStringLiteral("chester"));
    ASSERT_EQ(ProbePickerViewModel::profiles().size(), 3); // plan 0057: + "Nordic chip"
    EXPECT_TRUE(ProbePickerViewModel::profileChoice());
    EXPECT_EQ(picker.profileName(), QStringLiteral("CHESTER"));
    EXPECT_EQ(picker.targetId(), QStringLiteral("app"));
    EXPECT_FALSE(picker.targetChoice());
    EXPECT_TRUE(picker.targets().isEmpty());
    picker.setTargetId(QStringLiteral("lte")); // ignored: no target choice (ADR-0233)
    EXPECT_EQ(picker.targetId(), QStringLiteral("app"));
    EXPECT_EQ(ProbePickerViewModel::targetTitle(QStringLiteral("chester"), QStringLiteral("app")),
              QStringLiteral("Application MCU (nRF52840)"));
    EXPECT_EQ(ProbePickerViewModel::targetTitle(QStringLiteral("chester"), QStringLiteral("lte")),
              QStringLiteral("LTE MCU (nRF9151 / nRF9160)"));
}

// Plan 0039 (ADR-0274): the STM32 chip device has a Chip choice; the first chip by default.
TEST_F(ProbePickerTest, Stm32DeviceHasAChipChoice) {
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    picker.setProfileId(QStringLiteral("stm32"));
    EXPECT_EQ(picker.profileName(), QStringLiteral("STM32 chip"));
    ASSERT_TRUE(picker.targetChoice());
    const QVariantList targets = picker.targets();
    ASSERT_EQ(targets.size(), 10);
    EXPECT_EQ(picker.targetId(), QStringLiteral("stm32l0-cat1-8k"));
    const QVariantMap s1 = targets.at(5).toMap();
    EXPECT_EQ(s1.value(QStringLiteral("id")).toString(), QStringLiteral("stm32l0-cat3-64k"));
    EXPECT_EQ(s1.value(QStringLiteral("title")).toString(),
              QStringLiteral("STM32L0 cat. 3, 64 KiB"));
    EXPECT_TRUE(s1.value(QStringLiteral("hint")).toString().contains(QStringLiteral("CHESTER-S1")));
    EXPECT_TRUE(s1.value(QStringLiteral("hint"))
                    .toString()
                    .contains(QStringLiteral("for CHESTER-Z, use the CHESTER-Z entry")));
    // Plan 0069 F3 (ADR-0473): CHESTER-Z after the family entries.
    const QVariantMap chesterZ = targets.at(9).toMap();
    EXPECT_EQ(chesterZ.value(QStringLiteral("id")).toString(), QStringLiteral("chester-z"));
    EXPECT_EQ(chesterZ.value(QStringLiteral("title")).toString(), QStringLiteral("CHESTER-Z"));
    EXPECT_TRUE(chesterZ.value(QStringLiteral("hint"))
                    .toString()
                    .contains(QStringLiteral("CHESTER-Z1 extension module, STM32L010K8")));
    picker.setTargetId(QStringLiteral("stm32l0-cat3-64k"));
    EXPECT_EQ(picker.targetId(), QStringLiteral("stm32l0-cat3-64k"));
    EXPECT_EQ(ProbePickerViewModel::targetTitle(QStringLiteral("stm32"),
                                                QStringLiteral("stm32l0-cat3-64k")),
              QStringLiteral("STM32L0 cat. 3, 64 KiB"));
    picker.setProfileId(QStringLiteral("chester")); // another device: its console target again
    EXPECT_EQ(picker.targetId(), QStringLiteral("app"));
}

// Plan 0073 F1 (ADR-0488): the hint under Device comes from the profiles (the STM32 chip entry
// covers CHESTER-Z), whatever device is chosen.
TEST_F(ProbePickerTest, DeviceHintNamesTheChesterZEntry) {
    const auto app = makeApp();
    ProbePickerViewModel& picker = *app->currentTabViewModel()->picker();
    const QString hint =
        QStringLiteral("For the CHESTER-Z module, choose STM32 chip and then CHESTER-Z.");
    EXPECT_EQ(ProbePickerViewModel::deviceHint(), hint);
    QSignalSpy changed(&picker, &ProbePickerViewModel::profileIdChanged);
    picker.retranslate(); // a language switch re-reads it
    EXPECT_EQ(changed.count(), 1);
    picker.setProfileId(QStringLiteral("stm32"));
    EXPECT_EQ(picker.property("deviceHint").toString(), hint);
}

// ---- plan 0035: wizard mode (ADR-0252) ----------------------------------------------------------

TEST_F(ProbePickerTest, WizardStepIsRegistered) {
    const auto app = makeApp();
    EXPECT_EQ(app->wizardRegistry().embedded(hwio::gui::probePickerStepName),
              QUrl(QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/wizard/ProbePickerStep.qml")));
}

TEST_F(ProbePickerTest, WizardModeDisablesProbesOfTabsAndNeverSwitchesTabs) {
    const auto app = makeApp();
    ASSERT_TRUE(app->currentTabViewModel()->configure(QStringLiteral("chester"),
                                                      QStringLiteral("app"), 801000002));
    app->newTab();
    const int currentTab = app->currentTab();
    QObject wizard;
    ProbePickerViewModel* picker = app->makeProbePicker(&wizard);
    ASSERT_NE(picker, nullptr);
    EXPECT_EQ(picker->parent(), &wizard); // Qt parent ownership
    EXPECT_TRUE(picker->wizardMode());
    QSignalSpy activate(picker, &ProbePickerViewModel::tabActivationRequested);
    QSignalSpy connectSpy(picker, &ProbePickerViewModel::connectRequested);
    EXPECT_FALSE(picker->selectedSerial());
    picker->setActive(true);
    ASSERT_TRUE(waitForRows(*picker, 2));
    // "In use (tab 1)" and disabled; the only free probe is preselected.
    EXPECT_EQ(role(*picker, 1, ProbePickerViewModel::InUseTabRole).toInt(), 1);
    EXPECT_FALSE(role(*picker, 1, ProbePickerViewModel::SelectableRole).toBool());
    EXPECT_TRUE(role(*picker, 0, ProbePickerViewModel::SelectableRole).toBool());
    EXPECT_EQ(picker->selectedRow(), 0);
    EXPECT_EQ(picker->selectedSerial(), std::optional<std::uint32_t>(801000001U));
    picker->choose(1);
    picker->setSelectedRow(1);
    EXPECT_EQ(activate.count(), 0);
    EXPECT_EQ(app->currentTab(), currentTab);
    EXPECT_EQ(picker->selectedSerial(), std::optional<std::uint32_t>(801000001U));
    picker->connectSelected(); // no Connect in a wizard
    EXPECT_EQ(connectSpy.count(), 0);
    // The tabs' pickers keep their behaviour.
    ProbePickerViewModel& tabPicker = *app->currentTabViewModel()->picker();
    EXPECT_FALSE(tabPicker.wizardMode());
    tabPicker.setActive(true);
    ASSERT_TRUE(waitForRows(tabPicker, 2));
    EXPECT_TRUE(role(tabPicker, 1, ProbePickerViewModel::SelectableRole).toBool());
}

TEST_F(ProbePickerTest, WizardPickerFollowsTabsAndReservations) {
    const auto app = makeApp();
    QObject wizard;
    ProbePickerViewModel* picker = app->makeProbePicker(&wizard);
    picker->setActive(true);
    ASSERT_TRUE(waitForRows(*picker, 2));
    EXPECT_FALSE(picker->selectedSerial()); // two free probes: nothing preselected
    picker->choose(1);
    EXPECT_EQ(picker->selectedSerial(), std::optional<std::uint32_t>(801000002U));
    // A tab (e.g. opened by MCP) takes the selected probe: updated at once, not with the next scan.
    ASSERT_TRUE(app->currentTabViewModel()->configure(QStringLiteral("chester"),
                                                      QStringLiteral("app"), 801000002));
    EXPECT_EQ(role(*picker, 1, ProbePickerViewModel::InUseTabRole).toInt(), 1);
    EXPECT_EQ(picker->selectedSerial(), std::optional<std::uint32_t>(801000001U)); // the free one
    // Plan 0036: a probe reserved for a firmware update is not selectable.
    {
        const auto reservation = app->sessionRegistry().reserve(801000001);
        ASSERT_TRUE(reservation.valid());
        picker->updateFromScanner();
        EXPECT_TRUE(role(*picker, 0, ProbePickerViewModel::UpdatingFirmwareRole).toBool());
        EXPECT_FALSE(role(*picker, 0, ProbePickerViewModel::SelectableRole).toBool());
        EXPECT_FALSE(picker->selectedSerial());
    }
    picker->updateFromScanner();
    EXPECT_EQ(picker->selectedSerial(), std::optional<std::uint32_t>(801000001U));
}

TEST_F(ProbePickerTest, WizardPickerDestroyedWithAScanPending) {
    // TSan: the wizard closes while a scan result is on its way to the GUI thread; the picker's
    // connections end with it and the scanner is released.
    const auto app = makeApp();
    hwio::gui::ProbeScanner& scanner = app->probeScanner();
    for (int i = 0; i < 5; ++i) {
        auto wizard = std::make_unique<QObject>();
        QPointer<ProbePickerViewModel> picker = app->makeProbePicker(wizard.get());
        picker->setActive(true);
        EXPECT_EQ(scanner.activeCount(), 1);
        picker->refresh();
        spin(std::chrono::milliseconds(i * 20));
        wizard.reset();
        EXPECT_TRUE(picker.isNull());
        EXPECT_EQ(scanner.activeCount(), 0);
    }
    scanner.scanNow();
    spin(std::chrono::milliseconds(300));
}

} // namespace
