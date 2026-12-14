#pragma once

// Fixture of the GUI view model tests: a temporary directory with the settings file, the probe
// locks, the J-Link library copies and console files; the fake J-Link library with a scenario; an
// AppViewModel factory.

#include "fake/fake_keychain.h"
#include "fake_usb_hotplug_monitor.h"
#include "fake_usb_probe_scanner.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "hwio/device/session_registry.h"
#include "hwio/diag/environment.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "pages/builtin_pages.h"
#include "support/fake_jlink_scenario.h"
#include "support/test_page_view_model.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/sticker_database_service.h"
#include "wizard/wizard_view_model.h"

#include <QCoreApplication>
#include <QEvent>
#include <QEventLoop>
#include <QString>
#include <QTemporaryDir>
#include <QUrl>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace hwio::gui::test {

// Plan 0078 (D18): the fakes behind the J-Link auto-detect watcher of the tests' applications, so
// that no test depends on this machine's J-Link Software, USB devices or netlink socket. By
// default the `jlink-presence` check finds nothing (a set but missing library override, a fake USB
// scanner without devices) and the hot-plug monitor is a FakeUsbHotplugMonitor.
struct JLinkDetectionFakes {
    bool softwareFound = false; // the check's lookup: the fake library (found) or a missing path
    std::filesystem::path missingLibrary;
    std::filesystem::path instanceRoot; // the test's library copies and probe locks
    std::filesystem::path lockDirectory;
    std::shared_ptr<hwio::test::FakeUsbProbeScanner> usbScanner =
        std::make_shared<hwio::test::FakeUsbProbeScanner>();
    std::optional<Error> monitorStartError; // the next monitor's start() fails with it
    // The last monitor created (non-owning: the application's watcher owns it).
    hwio::test::FakeUsbHotplugMonitor* monitor = nullptr;
    int monitorsCreated = 0;
};

// Runs the event loop, including deferred deletes (deleteLater), until `done` or `timeout`.
inline bool waitFor(const std::function<bool()>& done,
                    std::chrono::milliseconds timeout = std::chrono::milliseconds(10000)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!done()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    return true;
}

inline void spin(std::chrono::milliseconds duration) {
    (void)waitFor([] { return false; }, duration);
}

// Plan 0052 / 0056: the wizard host of tab `index` (-1 = the current tab). The global wizards
// (setup) run in AppViewModel::globalWizard().
inline WizardViewModel& tabWizard(AppViewModel& app, int index = -1) {
    DeviceTabViewModel* tab = index < 0 ? app.currentTabViewModel() : app.tabs()->at(index);
    return *tab->wizard();
}

// Plan 0056: cancels every open wizard (the tabs' and the global one) and waits until they closed.
inline void closeAllWizards(AppViewModel& app) {
    for (int i = 0; i < app.tabs()->count(); ++i) {
        app.tabs()->at(i)->wizard()->cancel(true);
    }
    app.globalWizard()->cancel(true);
    (void)waitFor([&app] { return !app.anyWizardOpen(); });
}

class GuiTest : public ::testing::Test {
protected:
    void SetUp() override { ASSERT_TRUE(useFakeJLink(m_dir.path(), twoProbesScenario)); }
    void TearDown() override {
        qunsetenv("HWIO_FAKE_JLINK_SCENARIO");
        qunsetenv("HWIO_JLINK_LIBRARY");
    }

    void useScenario(const char* json) const { ASSERT_TRUE(useFakeJLink(m_dir.path(), json)); }

    [[nodiscard]] std::filesystem::path root() const { return {m_dir.path().toStdU16String()}; }
    [[nodiscard]] std::filesystem::path settingsFile() const { return root() / "Monitor.ini"; }

    [[nodiscard]] std::optional<Settings> openSettings() const {
        auto opened = Settings::openFile(settingsFile());
        if (!opened) {
            return std::nullopt;
        }
        return std::move(*opened);
    }

    [[nodiscard]] device::RegistryOptions registryOptions() const {
        return device::RegistryOptions{.instanceRoot = root() / "instances",
                                       .lockDirectory = root() / "locks",
                                       .consoleDirectory = root() / "console",
                                       .usbScanner =
                                           std::make_shared<hwio::test::FakeUsbProbeScanner>()};
    }

    // Plan 0042: the PC/SC backend of the tests' applications - a simulated service without
    // readers,
    // never this machine's smart-card service (tests that use NFC pass their own FakePcscApi).
    static Result<std::shared_ptr<hw::pcsc::IPcscApi>> noNfcReaders() {
        return std::shared_ptr<hw::pcsc::IPcscApi>(std::make_shared<hw::pcsc::FakePcscApi>());
    }

    // Plan 0068 (D18): the database of saved STICKERs of the tests' applications - a temporary
    // folder with the fake keychain (reporting no keychain: the master key goes to a key file
    // there), never the user's database or the OS keychain.
    [[nodiscard]] StickerDatabaseService::HostOptions stickerDatabase() const {
        return [directory = root() / "stickers"] {
            stickerdb::StickerDatabaseHost::Options options;
            options.open = [directory] {
                auto store = std::make_shared<stickerdb::FakeKeychainStore>();
                store->setAvailable(false);
                stickerdb::StickerDatabase::Options db;
                db.directory = directory;
                db.keychain = std::make_unique<stickerdb::FakeKeychain>(std::move(store));
                return stickerdb::StickerDatabase::open(std::move(db));
            };
            return options;
        };
    }

    // An AppViewModel with the built-in pages and the contract test page.
    [[nodiscard]] std::unique_ptr<AppViewModel> makeApp() const {
        return std::make_unique<AppViewModel>(AppOptions{
            .settings = openSettings(),
            .registry = registryOptions(),
            .scanInterval = std::chrono::milliseconds(200),
            .registerExtensions =
                [](AppViewModel& app) {
                    registerBuiltInPages(app);
                    registerTestPage(app, QUrl(QStringLiteral("qrc:/TestPage.qml")));
                },
            .crashDirectory = {},
            .nfcApiFactory = noNfcReaders,
            .stickerDatabase = {},
            // Plan 0078: the real quick lookup ($HWIO_JLINK_LIBRARY, the fake library)
            // unless a test chose found / not found (setJLinkSoftwarePresent).
            .jlinkSoftwarePresent = m_jlinkSoftware ? std::function<bool()>([this] {
                return m_jlinkSoftware.value_or(false);
            })
                                                    : std::function<bool()>(),
            .jlinkDetection = {
                .monitor = [fakes = m_detection]() -> std::unique_ptr<diag::IUsbHotplugMonitor> {
                    auto monitor = std::make_unique<hwio::test::FakeUsbHotplugMonitor>();
                    monitor->failStart(fakes->monitorStartError);
                    fakes->monitor = monitor.get();
                    ++fakes->monitorsCreated;
                    return monitor;
                },
                .environment =
                    [fakes = m_detection] {
                        diag::EnvironmentContext context;
                        context.jlink.environment =
                            fakes->softwareFound ? std::filesystem::path(HWIO_FAKE_JLINK_LIBRARY)
                                                 : fakes->missingLibrary;
                        context.usbScanner = fakes->usbScanner;
                        // A load (never expected) would land in the test's tree.
                        context.instanceRoot = fakes->instanceRoot;
                        context.lockDirectory = fakes->lockDirectory;
                        return context;
                    }}});
    }

    // Plan 0078 (D18): the watcher's fakes (live: later changes count too).
    [[nodiscard]] JLinkDetectionFakes& detection() const { return *m_detection; }

    // Plan 0078: the answer of the quick lookup of J-Link Software for the next makeApp() (live:
    // later changes count too).
    void setJLinkSoftwarePresent(bool present) { m_jlinkSoftware = present; }

private:
    QTemporaryDir m_dir;
    std::optional<bool> m_jlinkSoftware;
    std::shared_ptr<JLinkDetectionFakes> m_detection = [this] {
        auto fakes = std::make_shared<JLinkDetectionFakes>();
        fakes->missingLibrary = root() / "no-jlink" / "libjlinkarm.so";
        fakes->instanceRoot = root() / "instances";
        fakes->lockDirectory = root() / "locks";
        return fakes;
    }();
};

} // namespace hwio::gui::test
