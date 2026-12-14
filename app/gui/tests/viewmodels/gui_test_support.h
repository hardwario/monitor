#pragma once

// Fixture of the GUI view model tests: a temporary directory with the settings file, the probe
// locks, the J-Link library copies and console files; the fake J-Link library with a scenario; an
// AppViewModel factory.

#include "fake/fake_keychain.h"
#include "fake_usb_probe_scanner.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/device/session_registry.h"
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
        return std::make_unique<AppViewModel>(
            AppOptions{.settings = openSettings(),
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
                                                               : std::function<bool()>()});
    }

    // Plan 0078: the answer of the quick lookup of J-Link Software for the next makeApp() (live:
    // later changes count too).
    void setJLinkSoftwarePresent(bool present) { m_jlinkSoftware = present; }

private:
    QTemporaryDir m_dir;
    std::optional<bool> m_jlinkSoftware;
};

} // namespace hwio::gui::test
