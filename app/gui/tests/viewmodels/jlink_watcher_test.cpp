// The J-Link auto-detect watcher (plan/features/0078-first-start-jlink-question.md step 8, D18,
// D19; ADR-0508, ADR-0514): the `jlink-presence` check at the start and on window activation (one
// in flight, the StartupCheck's requester), the USB hot-plug monitor (fake: 0 / 1 / 100 events give
// one offer, stop during events, a failing start falls back silently), nothing while J-Link is on,
// no wizard request dropped because of the watcher, and no J-Link library load while off.

#include "fake_usb_hotplug_monitor.h"
#include "gui_test_support.h"
#include "hwio/core/error.h"
#include "hwio/core/usb_probe_scanner.h"
#include "hwio/diag/check.h"
#include "jlink_watcher.h"
#include "startup_check.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/jlink_use_controller.h"
#include "viewmodels/probe_picker_view_model.h"
#include "workers/diag_worker.h"
#include "workers/probe_scanner.h"

#include <QByteArray>
#include <QObject>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QStringLiteral>
#include <QtEnvironmentVariables>
#include <QtTypes>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

namespace {

using hwio::gui::AppViewModel;
using hwio::gui::JLinkUseController;
using hwio::gui::JLinkWatcher;
using hwio::gui::StartupCheck;
using hwio::gui::test::spin;
using hwio::gui::test::waitFor;

const QString usbOfferText = QStringLiteral("A J-Link probe is connected. Turn on J-Link support?");
const QString softwareOfferText =
    QStringLiteral("J-Link Software is installed. Turn on J-Link support?");

std::vector<hwio::diag::UsbProbeDevice> oneSeggerDevice() {
    return {hwio::diag::UsbProbeDevice{.instanceId = "1-1",
                                       .productId = 0x0101,
                                       .serialNumber = 801000001,
                                       .driver = hwio::diag::UsbProbeDevice::Driver::NotApplicable,
                                       .driverDetail = {},
                                       .problemCode = std::nullopt}};
}

class JLinkWatcherTest : public hwio::gui::test::GuiTest {
protected:
    void TearDown() override {
        m_check.reset(); // before the application it refers to
        m_app.reset();
        GuiTest::TearDown();
    }

    // A later start (setup completed, the mode chosen) with J-Link on or off.
    void start(bool jlinkOn) {
        m_check.reset();
        m_app.reset();
        QSettings raw(QString::fromStdU16String(settingsFile().u16string()), QSettings::IniFormat);
        raw.setValue(QStringLiteral("ui/useJLink"),
                     jlinkOn ? QStringLiteral("on") : QStringLiteral("off"));
        raw.setValue(QStringLiteral("ui/mode"), QStringLiteral("advanced"));
        raw.setValue(QStringLiteral("setup/completedVersion"), QStringLiteral("2.1.0"));
        raw.sync();
        m_app = makeApp();
    }

    // StartupCheck::run (main()): the decision and the watcher.
    JLinkWatcher& runStartup() {
        m_check = std::make_unique<StartupCheck>(*m_app, nullptr);
        m_check->run();
        return *m_check->watcher();
    }

    // Waits until the watcher has no check in flight any more.
    [[nodiscard]] static bool settle(const JLinkWatcher& watcher) {
        return waitFor([&watcher] { return !watcher.checkInFlight(); });
    }

    [[nodiscard]] AppViewModel& app() { return *m_app; }
    [[nodiscard]] JLinkUseController& jlink() { return *m_app->jlinkUse(); }
    [[nodiscard]] hwio::test::FakeUsbHotplugMonitor& monitor() const {
        return *detection().monitor;
    }

private:
    std::unique_ptr<AppViewModel> m_app;
    std::unique_ptr<StartupCheck> m_check;
};

// D18, D19: 0 / 1 / 100 SEGGER arrivals give no offer / one offer / one offer; after the first
// the monitor is stopped (from its own signal) and later arrivals change nothing.
TEST_F(JLinkWatcherTest, HotplugEventsRaiseOneOffer) {
    for (const int events : {0, 1, 100}) {
        SCOPED_TRACE(events);
        detection().monitorsCreated = 0;
        start(false);
        JLinkWatcher& watcher = runStartup();
        ASSERT_TRUE(watcher.watching());
        ASSERT_TRUE(settle(watcher));
        ASSERT_EQ(detection().monitorsCreated, 1);
        ASSERT_TRUE(watcher.monitorRunning());
        EXPECT_FALSE(jlink().offer()); // the check found nothing
        QSignalSpy offers(&jlink(), &JLinkUseController::offerChanged);
        monitor().fire(events);
        spin(std::chrono::milliseconds(50));
        if (events == 0) {
            EXPECT_FALSE(jlink().offer());
            EXPECT_TRUE(watcher.monitorRunning());
            continue;
        }
        EXPECT_TRUE(jlink().offer());
        EXPECT_EQ(jlink().offerText(), usbOfferText);
        EXPECT_EQ(offers.count(), 1); // coalesced
        EXPECT_FALSE(watcher.monitorRunning());
        EXPECT_GE(monitor().stopCount(), 1);
        EXPECT_FALSE(watcher.watching());
        monitor().fire(5); // not listening any more
        spin(std::chrono::milliseconds(50));
        EXPECT_EQ(offers.count(), 1);
        // Activations no longer check (the offer was made in this run).
        const int checks = watcher.checksRequested();
        app().windowActivated();
        EXPECT_EQ(watcher.checksRequested(), checks);
    }
}

// TSan: arrivals from another thread while J-Link is turned on (the monitor stops); afterwards
// no offer is pending and none comes.
TEST_F(JLinkWatcherTest, StopDuringEvents) {
    start(false);
    JLinkWatcher& watcher = runStartup();
    ASSERT_TRUE(settle(watcher));
    hwio::test::FakeUsbHotplugMonitor& fake = monitor();
    std::jthread firing([&fake](const std::stop_token& stop) {
        while (!stop.stop_requested()) {
            fake.fire();
            std::this_thread::yield();
        }
    });
    spin(std::chrono::milliseconds(5));
    jlink().setEnabled(true); // turned on: the offer is answered, the monitor stops
    EXPECT_FALSE(watcher.monitorRunning());
    spin(std::chrono::milliseconds(20));
    firing.request_stop();
    firing.join();
    spin(std::chrono::milliseconds(20));
    EXPECT_TRUE(jlink().enabled());
    EXPECT_FALSE(jlink().offer());
    EXPECT_FALSE(watcher.watching());
}

// A monitor whose start fails (Linux: the netlink socket cannot be opened) falls back to the
// check without an error shown, and is not started again in this run.
TEST_F(JLinkWatcherTest, StartFailureFallsBackToTheCheck) {
    detection().monitorStartError = hwio::makeError(hwio::ErrorCode::IoReadFailed);
    detection().usbScanner->setResult(oneSeggerDevice());
    start(false);
    QSignalSpy writeFailed(&jlink(), &JLinkUseController::writeFailed);
    JLinkWatcher& watcher = runStartup();
    ASSERT_TRUE(settle(watcher));
    EXPECT_EQ(monitor().startCount(), 1);
    EXPECT_FALSE(watcher.monitorRunning());
    EXPECT_TRUE(jlink().offer()); // the start-up check saw the plugged-in probe
    EXPECT_EQ(jlink().offerText(), usbOfferText);
    EXPECT_TRUE(app().toasts().isEmpty());
    EXPECT_EQ(writeFailed.count(), 0);

    // Wanted again (on, off, then a new run: ADR-0517 hides the offer in the run that turned it
    // off): no second start of the monitor, the check runs.
    jlink().dismissOffer(false);
    jlink().setEnabled(true);
    jlink().setEnabled(false);
    EXPECT_FALSE(watcher.watching());
    jlink().resetRun();
    ASSERT_TRUE(watcher.watching());
    ASSERT_TRUE(settle(watcher));
    EXPECT_EQ(monitor().startCount(), 1);
    EXPECT_EQ(detection().monitorsCreated, 1);
    EXPECT_TRUE(jlink().offer());
}

// The check: J-Link Software found -> "installed"; a SEGGER USB device -> "connected"; nothing ->
// no offer, and a window activation checks again.
TEST_F(JLinkWatcherTest, CheckOffersSoftwareOrUsbDevice) {
    detection().softwareFound = true;
    detection().usbScanner->setResult(oneSeggerDevice());
    start(false);
    JLinkWatcher& found = runStartup();
    ASSERT_TRUE(settle(found));
    EXPECT_TRUE(jlink().offer());
    EXPECT_EQ(jlink().offerText(), softwareOfferText); // the software wins

    detection().softwareFound = false;
    detection().usbScanner->setResult(std::vector<hwio::diag::UsbProbeDevice>{});
    start(false);
    JLinkWatcher& nothing = runStartup();
    ASSERT_TRUE(settle(nothing));
    EXPECT_FALSE(jlink().offer());
    detection().usbScanner->setResult(oneSeggerDevice()); // plugged in, e.g. on macOS at start
    app().windowActivated();
    ASSERT_TRUE(settle(nothing));
    EXPECT_TRUE(jlink().offer());
    EXPECT_EQ(jlink().offerText(), usbOfferText);
}

// D18: one request in flight - activations while it runs are ignored; each later one checks.
TEST_F(JLinkWatcherTest, WindowActivationChecksAgainOneInFlight) {
    start(false);
    JLinkWatcher& watcher = runStartup();
    EXPECT_EQ(watcher.checksRequested(), 1);
    for (int i = 0; i < 5; ++i) {
        app().windowActivated();
    }
    EXPECT_EQ(watcher.checksRequested(), 1);
    ASSERT_TRUE(settle(watcher));
    app().windowActivated();
    EXPECT_EQ(watcher.checksRequested(), 2);
    ASSERT_TRUE(settle(watcher));
    EXPECT_FALSE(jlink().offer());
}

// Nothing runs while J-Link is on (no monitor, no check); off starts both; "Don't ask again"
// stops them.
TEST_F(JLinkWatcherTest, NothingWhileJLinkIsOn) {
    start(true);
    JLinkWatcher& watcher = runStartup();
    for (int i = 0; i < 3; ++i) {
        app().windowActivated();
    }
    spin(std::chrono::milliseconds(50));
    EXPECT_FALSE(watcher.watching());
    EXPECT_EQ(detection().monitorsCreated, 0);
    EXPECT_EQ(watcher.checksRequested(), 0);

    // ADR-0517: turning J-Link off watches nothing in this run; the next start (resetRun) does.
    jlink().setEnabled(false);
    EXPECT_FALSE(watcher.watching());
    EXPECT_EQ(detection().monitorsCreated, 0);
    EXPECT_EQ(watcher.checksRequested(), 0);
    jlink().resetRun();
    EXPECT_TRUE(watcher.watching());
    EXPECT_EQ(detection().monitorsCreated, 1);
    EXPECT_TRUE(watcher.monitorRunning());
    EXPECT_EQ(watcher.checksRequested(), 1);
    ASSERT_TRUE(settle(watcher));

    jlink().dismissOffer(true); // [Don't ask again] (ui/offerJLink = false)
    EXPECT_FALSE(watcher.watching());
    EXPECT_FALSE(watcher.monitorRunning());
    app().windowActivated();
    EXPECT_EQ(watcher.checksRequested(), 1);
}

// Queue (ADR-0394, maxQueued = 12): the requests of 8 tabs' wizards and the global wizard stay
// pending while the watcher checks at the start and on repeated window activations - none is
// dropped because of the watcher.
TEST_F(JLinkWatcherTest, NoWizardRequestIsDroppedByTheWatcher) {
    const std::filesystem::path log = root() / "nrfutil.log";
    qputenv("HWIO_FAKE_NRFUTIL_MODE", "slowversion"); // the version probe answers after 30 s
    qputenv("HWIO_FAKE_NRFUTIL_LOG", QByteArray::fromStdString(log.string()));
    start(false);
    hwio::gui::DiagWorker& worker = app().diagWorker();
    std::vector<quint64> dropped;
    QObject::connect(&worker, &hwio::gui::DiagWorker::requestDropped, &app(),
                     [&dropped](quint64 generation) { dropped.push_back(generation); });
    const auto request = [this](std::uint64_t requester) {
        hwio::gui::DiagWorker::ChecksRequest checks;
        checks.context.nrfutil.option = std::filesystem::path(HWIO_FAKE_NRFUTIL);
        checks.context.instanceRoot = root() / "instances";
        checks.context.lockDirectory = root() / "locks";
        checks.context.settingsDir = root() / "settings";
        checks.context.logDir = root() / "logs";
        checks.ids = {"nrfutil"};
        checks.requester = requester;
        return checks;
    };
    // The worker is kept busy by the slow version probe.
    const std::uint64_t blocker = worker.runChecks(request(worker.newRequester()));
    ASSERT_TRUE(waitFor([&log] { return std::filesystem::exists(log); }));
    constexpr int wizardCount = 9; // 8 tabs' wizards + the global wizard, one requester each
    std::vector<std::uint64_t> wizards;
    wizards.reserve(wizardCount);
    for (int i = 0; i < wizardCount; ++i) {
        wizards.push_back(worker.runChecks(request(worker.newRequester())));
    }
    JLinkWatcher& watcher = runStartup();
    for (int i = 0; i < 20; ++i) {
        app().windowActivated();
        spin(std::chrono::milliseconds(2));
    }
    spin(std::chrono::milliseconds(50));
    EXPECT_TRUE(dropped.empty());
    EXPECT_EQ(watcher.checksRequested(), 1); // its one request waits too
    EXPECT_TRUE(watcher.checkInFlight());

    for (const std::uint64_t generation : wizards) {
        worker.cancel(generation);
    }
    worker.cancel(blocker); // stops the version probe; the watcher's check runs then
    EXPECT_TRUE(settle(watcher));
    EXPECT_TRUE(dropped.empty());
    qunsetenv("HWIO_FAKE_NRFUTIL_MODE");
    qunsetenv("HWIO_FAKE_NRFUTIL_LOG");
}

// No J-Link library load while off over a start (with the watcher's checks, J-Link Software found
// by the file-system lookup) and a Choose device visit: no `jlink-software` check, no probe scan,
// no library copy in the instance root. Positive control: on, with the J-Link view, it loads.
TEST_F(JLinkWatcherTest, NoLibraryLoadWhileOff) {
    detection().softwareFound = true; // the lookup finds the fake library; it must not load it
    start(false);
    int scans = 0;
    QObject::connect(&app().probeScanner(), &hwio::gui::ProbeScanner::scanned, &app(),
                     [&scans] { ++scans; });
    int jlinkChecks = 0;
    QObject::connect(&app().diagWorker(), &hwio::gui::DiagWorker::checkProgress, &app(),
                     [&jlinkChecks](quint64, const hwio::diag::CheckResult& result) {
                         jlinkChecks += result.id == "jlink-software" ? 1 : 0;
                     });
    const std::filesystem::path instances = root() / "instances";
    ASSERT_FALSE(std::filesystem::exists(instances)); // nothing loaded the library yet
    JLinkWatcher& watcher = runStartup();
    ASSERT_TRUE(settle(watcher));
    EXPECT_TRUE(jlink().offer()); // found by the lookup
    app().windowActivated();
    ASSERT_TRUE(settle(watcher));
    app().newTab(); // a Choose device visit
    hwio::gui::DeviceTabViewModel& tab = *app().currentTabViewModel();
    EXPECT_EQ(tab.transport(), QStringLiteral("ble"));
    EXPECT_FALSE(tab.picker()->active());
    spin(std::chrono::milliseconds(700)); // > 3 scan intervals
    EXPECT_EQ(scans, 0);
    EXPECT_EQ(jlinkChecks, 0);
    EXPECT_FALSE(std::filesystem::exists(instances)); // the library was never copied
    jlink().setEnabled(true);
    tab.setTransport(QStringLiteral("jlink"));
    tab.picker()->setActive(true);
    EXPECT_TRUE(waitFor([&scans] { return scans > 0; }));
    EXPECT_TRUE(std::filesystem::exists(instances));
    tab.picker()->setActive(false);
}

} // namespace
