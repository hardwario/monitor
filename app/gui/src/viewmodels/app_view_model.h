#pragma once

// View model of the application window (ADR-0003: no logic in QML;
// plan/features/0004-m3-gui-shell.md).
//
// Owns the GUI's application state: the SettingsStore, the PageRegistry (pages and settings
// sections), the ShortcutRegistry, the SessionRegistry, the ProbeScanner worker, the device tabs
// (≤ 8; every start opens one Choose device tab, tabs are not saved: ADR-0388), the global page
// view models, the toasts (≤ 3 visible) and the theme. Language switching is forwarded to the
// LanguageManager. Amended by 0021 (ADR-0172): Settings opens as a tab after the device tabs (rail
// item, Ctrl+,, "Open Settings" actions); currentTab may be its row; globalPage() is "settings"
// while it is current.
//
// Ownership: created by main() (and the test runners) on the stack with the application object as
// QObject parent, so that the QML singleton factory create() finds it as a direct child of the
// application; QML never owns it. The destructor closes the tabs (and so their sessions) before
// the registries and the scanner go away. GUI thread only.

#include "hwio/core/settings.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "hwio/device/nfc_backend.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/ble/ble_api.h"
#include "hwio/hw/ble/ble_host.h"
#include "hwio/hw/jlink/library_locator.h"
#include "settings_store.h"
#include "sound/result_sound.h"
#include "update_service.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/history_store.h"
#include "viewmodels/jlink_use_controller.h"
#include "viewmodels/page_list_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/probe_firmware_view_model.h"
#include "viewmodels/probe_picker_view_model.h"
#include "viewmodels/shortcut_registry.h"
#include "viewmodels/sticker_database_service.h"
#include "viewmodels/ui_mode_controller.h"
#include "viewmodels/update_view_model.h"
#include "wizard/report_view_model.h"
#include "wizard/wizard_launcher.h"
#include "wizard/wizard_registry.h"
#include "wizard/wizard_view_model.h"
#include "workers/ble_service.h"
#include "workers/diag_worker.h"
#include "workers/nfc_service.h"
#include "workers/probe_scanner.h"

#include <QJsonArray>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQmlIntegration>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class QJSEngine;
class QNetworkAccessManager;
class QQmlEngine;
class QWindow;

namespace hwio::firmware {
class FirmwareCache;
} // namespace hwio::firmware

namespace hwio::gui {

class DeviceTabViewModel;
class LanguageManager;
class AppViewModel;

struct AppOptions {
    std::optional<Settings> settings; // empty: in-memory settings for this run
    device::RegistryOptions registry; // instance, lock and console directories
    std::chrono::milliseconds scanInterval = ProbeScanner::defaultInterval;
    // Registers the pages, settings sections, setting keys and page shortcuts of the GUI plans
    // (0004's placeholders, 0005, 0006), before the first tab exists.
    std::function<void(AppViewModel&)> registerExtensions;
    // Plan 0015 B3 (ADR-0123): the crash directory (hwio::crash::defaultDirectory() in main();
    // empty: no crash notice).
    std::filesystem::path crashDirectory;
    // Plan 0012 (ADR-0228): Bluetooth. Off: no BleService (no Bluetooth view, BLE tabs are not
    // restored). The factory creates the BLE API on the BLE thread (tests: the fake BLE API).
    bool bluetooth = true;
    ble::BleHost::ApiFactory bleApiFactory = ble::createBleApi;
    // Plan 0042 (ADR-0348): NFC. Off: no NfcService (no NFC view). The factory creates the PC/SC
    // backend on first use (tests: a FakePcscApi).
    bool nfc = true;
    NfcService::ApiFactory nfcApiFactory = device::createPcscApi;
    // Plan 0068 (ADR-0463, ADR-0468): the options of the database of saved STICKERs
    // (main(): stickerdb::appDatabaseOptions - <AppData>/stickers with the OS keychain; tests: a
    // temporary database with the fake keychain). Null: no database in this run. hwio_gui itself
    // never links the OS keychain adapter.
    StickerDatabaseService::HostOptions stickerDatabase;
    // Plan 0078 (ADR-0506, D1, D2): the quick lookup of J-Link Software (file system only, no
    // library load). Empty: jlink::locateLibrary(locatorOptions()); tests inject their own.
    std::function<bool()> jlinkSoftwarePresent;
    // Plan 0078 (D18, ADR-0508, ADR-0514): the J-Link auto-detect watcher's seams. Empty: the
    // platform hot-plug monitor (diag::platformUsbHotplugMonitor) and diagEnvironment() for the
    // `jlink-presence` check; tests inject a fake monitor and their own lookup / USB scanner.
    struct JLinkDetection {
        std::function<std::unique_ptr<diag::IUsbHotplugMonitor>()> monitor;
        std::function<diag::EnvironmentContext()> environment;
    };
    JLinkDetection jlinkDetection;
};

class AppViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString buildInfo READ buildInfo CONSTANT)
    // ADR-0459: the number of page shortcuts registered ("page.1" … "page.<count>", at most 9).
    Q_PROPERTY(int pageShortcutCount READ pageShortcutCount CONSTANT)
    Q_PROPERTY(QString language READ language NOTIFY languageChanged)
    Q_PROPERTY(QVariantList availableLanguages READ availableLanguages CONSTANT)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged) // system|light|dark
    Q_PROPERTY(bool reducedMotion READ reducedMotion CONSTANT)
    Q_PROPERTY(hwio::gui::DeviceTabListModel* tabs READ tabs CONSTANT)
    Q_PROPERTY(int currentTab READ currentTab WRITE setCurrentTab NOTIFY currentTabChanged)
    Q_PROPERTY(hwio::gui::DeviceTabViewModel* currentTabViewModel READ currentTabViewModel NOTIFY
                   currentTabChanged)
    Q_PROPERTY(int maxTabs READ maxTabs CONSTANT)
    // Pages for the rail and the page hosts, in order; titles translated (review S9).
    Q_PROPERTY(hwio::gui::PageListModel* pages READ pages CONSTANT)
    // "settings" while the Settings tab is current (0021, ADR-0172), "" = a device tab's page.
    Q_PROPERTY(QString globalPage READ globalPage NOTIFY globalPageChanged)
    // 0021: the Settings section the Settings tab was opened for ("" = the top).
    Q_PROPERTY(QString settingsSection READ settingsSection NOTIFY settingsSectionRequested)
    Q_PROPERTY(int windowWidth READ windowWidth WRITE setWindowWidth NOTIFY railCompactChanged)
    Q_PROPERTY(bool railCompact READ railCompact NOTIFY railCompactChanged) // width < 1100
    // Plan 0052: the "shortcuts" content view is open (F1, Ctrl+/; tests).
    Q_PROPERTY(bool shortcutOverlayVisible READ shortcutOverlayVisible WRITE
                   setShortcutOverlayVisible NOTIFY shortcutOverlayVisibleChanged)
    // Plan 0052 (ADR-0387): the content view shown over the page area of the current tab (or the
    // Settings tab): "report", "probeFirmware", "join", "share", "shortcuts", or ""
    // (none, or the open one belongs to another tab).
    Q_PROPERTY(QString overlayView READ overlayView NOTIFY overlayViewChanged)
    Q_PROPERTY(hwio::gui::ShortcutRegistry* shortcuts READ shortcuts CONSTANT)
    Q_PROPERTY(hwio::gui::SettingsStore* settings READ settingsStore CONSTANT)
    Q_PROPERTY(QStringList toasts READ toasts NOTIFY toastsChanged)
    Q_PROPERTY(QString jlinkLibraryPath READ jlinkLibraryPath NOTIFY jlinkLibraryChanged)
    Q_PROPERTY(QString jlinkLibraryVersion READ jlinkLibraryVersion NOTIFY jlinkLibraryChanged)
    // M4 (plan/features/0007): the launcher and the diagnostic report. Plan 0052 (ADR-0386): the
    // per-tab wizards are DeviceTabViewModel.wizard; globalWizard hosts the global ones (setup).
    Q_PROPERTY(hwio::gui::WizardViewModel* globalWizard READ globalWizard CONSTANT)
    Q_PROPERTY(hwio::gui::WizardLauncher* launcher READ launcher CONSTANT)
    Q_PROPERTY(hwio::gui::ReportViewModel* report READ report CONSTANT)
    // Plan 0037 (ADR-0247): docs/<UI language>/index.md on GitHub at the release tag.
    Q_PROPERTY(QString documentationUrl READ documentationUrl NOTIFY languageChanged)
    // Plan 0015 B3 (ADR-0123): the previous run crashed (the crash handler's marker exists); the
    // shell shows CrashNoticeBanner until reportCrash() or dismissCrashNotice().
    Q_PROPERTY(bool crashedLastRun READ crashedLastRun NOTIFY crashedLastRunChanged)
    // Plan 0016 C2 (ADR-0116): the update banner and the update block of Settings > About.
    Q_PROPERTY(hwio::gui::UpdateViewModel* update READ update CONSTANT)
    // Plan 0036: the J-Link firmware update (ProbeFirmwareView, plan 0052).
    Q_PROPERTY(hwio::gui::ProbeFirmwareViewModel* probeFirmware READ probeFirmware CONSTANT)
    // Plan 0045 (ADR-0359): the user mode Basic / Advanced / Expert and the first-start choice.
    Q_PROPERTY(hwio::gui::UiModeController* uiMode READ uiMode CONSTANT)
    // Plan 0078 (ADR-0506, ADR-0507): "Will you use a J-Link?" and the auto-detect offer.
    Q_PROPERTY(hwio::gui::JLinkUseController* jlinkUse READ jlinkUse CONSTANT)
    // Plan 0068: the database of saved STICKERs (Settings → STICKER, the unknown-device view).
    Q_PROPERTY(hwio::gui::StickerDatabaseService* stickers READ stickers CONSTANT)

public:
    static constexpr int railBreakpoint = 1100; // ADR-0061
    static constexpr std::size_t maxVisibleToasts = 3;
    static constexpr std::size_t maxQueuedToasts = 16;
    static constexpr std::chrono::milliseconds toastDuration{4000};

    explicit AppViewModel(AppOptions options, QObject* parent = nullptr);
    ~AppViewModel() override;
    AppViewModel(const AppViewModel&) = delete;
    AppViewModel& operator=(const AppViewModel&) = delete;
    AppViewModel(AppViewModel&&) = delete;
    AppViewModel& operator=(AppViewModel&&) = delete;

    // QML singleton factory: the instance created by main() (a direct child of the application).
    // Without one (should not happen), a default instance owned by the engine is created.
    static AppViewModel* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

    // The setting keys of the shell (ui/*, jlink/*, rtt/*, probes/*); also used by main() for the
    // "already running" dialog, which needs the language and the theme before this object exists.
    static void registerShellKeys(SettingsStore& store);

    void setLanguageManager(LanguageManager* manager);
    // Restores the window geometry (ui/windowGeometry); saveState() stores it. Plan 0078 (D18):
    // windowActivated() whenever the window becomes active.
    void attachWindow(QWindow* window);
    // Brings the window to the front (second instance, ADR-0058).
    void activateWindow();

    [[nodiscard]] static QString version();
    [[nodiscard]] static QString buildInfo();
    [[nodiscard]] QString language() const;
    // The language in use ("en", "cs"; "en" without a LanguageManager) - plan 0021, ADR-0167.
    [[nodiscard]] QString effectiveLanguage() const;
    [[nodiscard]] QVariantList availableLanguages() const { return m_availableLanguages; }
    Q_INVOKABLE void setLanguage(const QString& code);
    [[nodiscard]] QString theme() const;
    void setTheme(const QString& theme);
    [[nodiscard]] bool reducedMotion() const noexcept { return m_reducedMotion; }

    [[nodiscard]] DeviceTabListModel* tabs() const { return m_tabs; }
    [[nodiscard]] int currentTab() const noexcept { return m_currentTab; }
    void setCurrentTab(int index);
    [[nodiscard]] DeviceTabViewModel* currentTabViewModel() const;
    [[nodiscard]] static int maxTabs() { return static_cast<int>(DeviceTabListModel::maxTabs); }
    [[nodiscard]] PageListModel* pages() const { return m_pageList; }
    [[nodiscard]] QString globalPage() const;
    [[nodiscard]] QString settingsSection() const { return m_settingsSection; }
    [[nodiscard]] int windowWidth() const noexcept { return m_windowWidth; }
    void setWindowWidth(int width);
    [[nodiscard]] bool railCompact() const noexcept { return m_windowWidth < railBreakpoint; }
    [[nodiscard]] bool shortcutOverlayVisible() const { return m_overlayId == shortcutsView(); }
    void setShortcutOverlayVisible(bool visible);
    // Plan 0052 (ADR-0387): the content views. One at a time app-wide; it belongs to the tab (or
    // the Settings tab) that was current when it opened. A tab switch closes it unless it runs an
    // operation (the report collecting or saving: it stays with its tab and is shown on return;
    // the J-Link firmware update: the switch is refused). The report and the J-Link firmware
    // update open their views themselves (ReportViewModel::show, ProbeFirmwareViewModel), the mode
    // choice while the mode is not chosen.
    [[nodiscard]] QString overlayView() const;
    // Opens `viewId` (one of the ids above) on the current tab. Another open view is closed first
    // (as by closeView()); while it runs an operation the request is refused (false) and the
    // running view is shown (its tab becomes current).
    Q_INVOKABLE bool openView(const QString& viewId);
    // × / Esc / Close: closes the open view; the report stops collecting, the J-Link firmware
    // update is cancelled (not while it writes: refused), the mode choice stores the
    // preselection.
    Q_INVOKABLE void closeView();
    [[nodiscard]] static QString shortcutsView() { return QStringLiteral("shortcuts"); }
    [[nodiscard]] ShortcutRegistry* shortcuts() const { return m_shortcuts; }
    [[nodiscard]] SettingsStore* settingsStore() const { return m_settings; }
    [[nodiscard]] QStringList toasts() const;
    [[nodiscard]] QString jlinkLibraryPath() const { return m_jlinkLibraryPath; }
    [[nodiscard]] QString jlinkLibraryVersion() const { return m_jlinkLibraryVersion; }
    [[nodiscard]] WizardViewModel* globalWizard() const { return m_globalWizard; }
    // Plan 0056: a wizard is open in the global instance or in any tab's (wizardsOpenChanged).
    [[nodiscard]] bool anyWizardOpen() const;
    [[nodiscard]] WizardLauncher* launcher() const { return m_launcher; }
    [[nodiscard]] ReportViewModel* report() const { return m_report; }
    [[nodiscard]] QString documentationUrl() const;

    // --- registries (extension registration and tests) ---
    [[nodiscard]] PageRegistry& pageRegistry() { return m_pages; }
    [[nodiscard]] device::SessionRegistry& sessionRegistry() { return *m_registry; }
    [[nodiscard]] ProbeScanner& probeScanner() { return *m_scanner; }
    // Plan 0012: nullptr when AppOptions::bluetooth is off.
    [[nodiscard]] BleService* bleService() { return m_ble.get(); }
    // M4: the wizard plans (0008-0010) register their wizards here (registerExtensions).
    [[nodiscard]] WizardRegistry& wizardRegistry() { return m_wizardRegistry; }
    [[nodiscard]] DiagWorker& diagWorker() { return *m_diagWorker; }
    // The environment of the checks (settings, overrides; GUI thread).
    [[nodiscard]] diag::EnvironmentContext diagEnvironment() const;
    // Plan 0078 (D18): the context of the watcher's `jlink-presence` check
    // (AppOptions::jlinkDetection, else diagEnvironment()) and a new, unstarted USB hot-plug
    // monitor (else the platform one; null: none). The caller owns the monitor.
    [[nodiscard]] diag::EnvironmentContext jlinkPresenceEnvironment() const;
    [[nodiscard]] std::unique_ptr<diag::IUsbHotplugMonitor> makeUsbHotplugMonitor() const;
    // The console command histories, shared by the tabs per (profile, target) (plan 0005).
    [[nodiscard]] HistoryStore& historyStore() { return *m_history; }
    // Environment, the jlink/libraryPath setting and the search paths of this OS.
    [[nodiscard]] jlink::LocatorOptions locatorOptions() const;
    // Plan 0035 (ADR-0252): the probe picker of a wizard's Embedded `probe-picker` step, in wizard
    // mode, sharing the ProbeScanner, the "in use by tab N" lookup and the firmware-update
    // reservation with the tabs' pickers. Qt parent ownership: `parent` (the wizard); one per open
    // wizard: at most 9 (8 tabs + the global setup wizard, plan 0056).
    [[nodiscard]] ProbePickerViewModel* makeProbePicker(QObject* parent);

    // --- tabs ---
    Q_INVOKABLE void newTab();
    // Plan 0044: the Join support session dialog. checkJoinInput(): {valid, code ("482 913"),
    // codeValue, foreignRelay ("" or the link's server), error}. joinRemoteSession(): a remote
    // tab (the current tab while it chooses a device, else a new tab) joins the session on the
    // configured relay, or on the link's server when `allowForeignRelay` (ADR-0330). False when
    // the input is invalid, a foreign server is not allowed, or the tab limit is reached.
    Q_INVOKABLE [[nodiscard]] QVariantMap checkJoinInput(const QString& text) const;
    Q_INVOKABLE bool joinRemoteSession(const QString& text, bool allowForeignRelay);
    // The configured relay (setting remote/relayUrl or the default) as a URL.
    [[nodiscard]] QUrl relayUrl() const;
    // Plan 0078 (D5): Choose device in its default transport (Bluetooth while J-Link use is off) on
    // the current device tab while it chooses, else on a new tab, which becomes current.
    void showChooseDevice();
    // Plan 0014 (ADR-0244): a Choose-device tab at the end without switching to it (MCP connect);
    // nullptr when the tab limit is reached.
    DeviceTabViewModel* appendTab();
    // Closes a tab. While a page of it is busy and !force: closeConfirmationNeeded. With force:
    // cancels the operation and closes when the page has finished. Plan 0042 (ADR-0456): with
    // unsaved STICKER configuration changes (or an open alarm wizard) and !force:
    // discardConfirmationNeeded. The last tab is replaced by an empty Choose device tab.
    Q_INVOKABLE void closeTab(int index, bool force = false);
    // The same for a tab object (the close confirmation keeps the tab, not its index; review S6).
    // Ignored when the tab is gone.
    Q_INVOKABLE void closeTabObject(hwio::gui::DeviceTabViewModel* tab, bool force);
    // Plan 0042 (ADR-0456): [Discard] of the unsaved-changes question of a closing tab.
    Q_INVOKABLE void discardAndCloseTab(hwio::gui::DeviceTabViewModel* tab);
    Q_INVOKABLE void nextTab();
    Q_INVOKABLE void previousTab();
    // Selects a per-tab page of the current tab (and leaves a global page).
    Q_INVOKABLE void showPage(const QString& pageId);
    // ADR-0459: Ctrl+N - the Nth page (1..9) the current device tab shows, in rail order.
    Q_INVOKABLE void showPageNumber(int number);
    [[nodiscard]] int pageShortcutCount() const noexcept { return m_pageShortcutCount; }
    // 0021 (ADR-0172): opens the Settings tab; plan 0043 (ADR-0457): a global page is a row like
    // Settings ("sticker-templates").
    Q_INVOKABLE void openGlobalPage(const QString& pageId);
    // Closes the current global row (Settings when none is current).
    Q_INVOKABLE void closeGlobalPage();
    // Plan 0043: closes the row of a global page.
    Q_INVOKABLE void closeGlobal(const QString& pageId);
    // 0021 (ADR-0172): opens the Settings tab (or switches to it) and scrolls to `sectionId`
    // ("general", "console", "jlink", "nrfutil", "about"; "" = the top). The tab exists only while
    // it is open: not counted in the tab limit. Plan 0045 (ADR-0361): a section (or the row
    // `rowId`) hidden by the user mode is shown until Settings is left.
    Q_INVOKABLE void openSettings(const QString& sectionId = {}, const QString& rowId = {});
    Q_INVOKABLE void closeSettings();
    // The Settings page scrolled to settingsSection: the request is done (review F8).
    Q_INVOKABLE void clearSettingsSection() { m_settingsSection.clear(); }
    // The view model of a global page.
    Q_INVOKABLE [[nodiscard]] QObject* globalPageViewModel(const QString& pageId) const;
    // Device bar shortcuts on the current tab (Ctrl+Shift+D, F4).
    Q_INVOKABLE void toggleConnection() const;
    Q_INVOKABLE void reconnect() const;

    // --- quit (ADR-0043) ---
    // false + quitConfirmationNeeded(text) while a page is busy. Plan 0042 (amendment 2026-12-01
    // point 8, ADR-0456): false + quitDiscardConfirmationNeeded(text) while a STICKER tab has
    // unsaved configuration changes or an open alarm wizard.
    Q_INVOKABLE bool canQuit();
    // [Cancel and quit]: cancels the operations; quitRequested when all pages have finished (after
    // the unsaved-changes question, if a tab still has unsaved changes then).
    Q_INVOKABLE void cancelOperationsAndQuit();
    // Plan 0042 (point 8): [Discard] of the unsaved-changes question on quit: discards the changes
    // of every tab (cancels the alarm wizards, reverts the forms) and quits as canQuit() allows.
    // [Stay] needs no call: nothing is pending.
    Q_INVOKABLE void discardChangesAndQuit();
    // Saves the window geometry (ui/windowGeometry); tabs are not saved (ADR-0388).
    Q_INVOKABLE void saveState();

    // --- misc ---
    Q_INVOKABLE void showToast(const QString& text);
    // Plan 0028 (ADR-0202): the only clipboard writer of the GUI. Empty text: nothing (no toast);
    // otherwise the clipboard and the toast `toast`, by default "Copied to clipboard.".
    Q_INVOKABLE void copyToClipboard(const QString& text, const QString& toast = QString());
    // Help → Documentation (opens the browser).
    Q_INVOKABLE void openDocumentation() const;
    // Plan 0037: a docs link in the UI language (effectiveLanguage) - `topicId` is the kebab-case
    // name of a hwio::DocsTopic ("install-jlink", "trouble-bluetooth"; unknown → the index page);
    // errorDocsLink: troubleshooting.md#<error id> (ADR-0258), empty for an unknown id.
    Q_INVOKABLE [[nodiscard]] QString docsLink(const QString& topicId) const;
    Q_INVOKABLE [[nodiscard]] QString errorDocsLink(const QString& errorId) const;

    [[nodiscard]] bool crashedLastRun() const noexcept { return m_crashedLastRun; }
    // [Create diagnostic report] of the crash notice: opens the report dialog (the report contains
    // the crash files) and acknowledges the crash.
    Q_INVOKABLE void reportCrash();
    // [Dismiss]: acknowledges the crash (hwio::crash::acknowledge), the notice is not shown again.
    Q_INVOKABLE void dismissCrashNotice();
    // Reads the crash marker again (start-up; tests).
    void refreshCrashNotice();

    [[nodiscard]] UpdateViewModel* update() const noexcept { return m_update; }
    [[nodiscard]] StickerDatabaseService* stickers() const noexcept { return m_stickers; }
    // ADR-0469: the batch result sound player (never null; silent until main() sets
    // createResultSound() - Qt Multimedia when built with it; tests set a fake player).
    [[nodiscard]] IResultSound& resultSound() const noexcept { return *m_resultSound; }
    void setResultSound(std::unique_ptr<IResultSound> sound);
    // Plan 0042: nullptr when AppOptions::nfc is off.
    [[nodiscard]] NfcService* nfcService() { return m_nfc.get(); }
    [[nodiscard]] ProbeFirmwareViewModel* probeFirmware() const noexcept { return m_probeFirmware; }
    [[nodiscard]] UiModeController* uiMode() const noexcept { return m_uiMode; }
    [[nodiscard]] JLinkUseController* jlinkUse() const noexcept { return m_jlinkUse; }
    [[nodiscard]] UpdateService& updateService() noexcept { return *m_updateService; }
    // One spin-box step on the grid of `step` (review S15): up from 1 → 10, from 10 → 20; down
    // from 15 → 10; clamped to [minimum, maximum]. direction: +1 / -1.
    Q_INVOKABLE [[nodiscard]] static int stepValue(int value, int step, int direction, int minimum,
                                                   int maximum);

signals:
    void languageChanged();
    void themeChanged();
    void currentTabChanged();
    void globalPageChanged();
    void settingsSectionRequested(const QString& sectionId);
    void railCompactChanged();
    void shortcutOverlayVisibleChanged();
    void overlayViewChanged(); // plan 0052
    void toastsChanged();
    void jlinkLibraryChanged();
    void crashedLastRunChanged();
    void closeConfirmationNeeded(hwio::gui::DeviceTabViewModel* tab, const QString& text);
    // Plan 0042: [Discard] -> discardAndCloseTab(tab), [Stay] -> nothing.
    void discardConfirmationNeeded(hwio::gui::DeviceTabViewModel* tab, const QString& text);
    void quitConfirmationNeeded(const QString& text);
    // Plan 0042 (point 8): [Discard] -> discardChangesAndQuit(), [Stay] -> nothing.
    void quitDiscardConfirmationNeeded(const QString& text);
    void quitRequested();
    // Plan 0035: a tab changed its probe or closed, or a probe's firmware-update reservation
    // changed; the wizards' pickers re-read the scanner (the tabs' pickers are updated directly).
    void probeUsageChanged();
    // Plan 0056: any wizard instance (global or a tab's) opened or closed.
    void wizardsOpenChanged();
    // Plan 0078 (D18): the window attached by attachWindow() became active (the J-Link Software
    // lookup of the auto-detect watcher runs again).
    void windowActivated();

private:
    struct Toast {
        std::uint64_t id = 0;
        QString text;
    };

    void registerShellShortcuts();
    void createGlobalPages();
    [[nodiscard]] std::unique_ptr<DeviceTabViewModel> makeTab();
    DeviceTabViewModel* addTab(std::unique_ptr<DeviceTabViewModel> tab);
    void removeTab(int index);
    void saveGeometry();
    void retranslate();
    void onScan(const ProbeScan& scan);
    void updateLocatorOptions();
    void expireToast(std::uint64_t id);
    void checkQuit();
    // Plan 0042 (point 8): the unsaved-changes question for quitting; empty when no tab has
    // unsaved changes.
    [[nodiscard]] QString unsavedChangesQuitText() const;
    [[nodiscard]] int tabUsingProbe(std::uint32_t serial, const DeviceTabViewModel* self) const;
    [[nodiscard]] int tabUsingBleDevice(const QString& deviceId,
                                        const DeviceTabViewModel* self) const;
    [[nodiscard]] QString bleOtherProgram(const QString& deviceId) const;
    // Plan 0042: another tab whose STICKER session uses `reader` (-1 = none); another tab of the
    // STICKER `serial`.
    [[nodiscard]] int tabUsingNfcReader(const QString& reader,
                                        const DeviceTabViewModel* self) const;
    [[nodiscard]] DeviceTabViewModel* stickerTab(std::uint32_t serial,
                                                 const DeviceTabViewModel* self) const;
    // Plan 0043 (merge 2026-12-02): a tool of a tab holds `reader`; every tab's STICKER watch
    // follows the holds (ADR-0459).
    [[nodiscard]] bool nfcReaderHeld(const QString& reader) const;
    void refreshNfcWatches();
    // A wizard's hand-off (plan/features/0007): "open-console", "open-flash-page",
    // "open-settings[:<section>]".
    void onHandOff(const QString& action, DeviceTabViewModel* tab);
    void onHandOffError(const ErrorInfo& error, DeviceTabViewModel* tab); // ADR-0297
    // ADR-0300: opens the per-tab wizard `wizardId` on `tab` after the handing-off one has
    // closed (the wizards' session passes to it); a failed open releases the session.
    void openChainedWizard(const QString& wizardId, DeviceTabViewModel* tab,
                           const ErrorInfo& context);
    // Plan 0052: the open content view.
    [[nodiscard]] bool overlayBusy() const; // it runs an operation
    // The J-Link firmware update writes: tab changes are refused (with a toast, true).
    [[nodiscard]] bool tabSwitchBlocked();
    // Plan 0078 (D1, D2): the quick lookup (AppOptions::jlinkSoftwarePresent, else locateLibrary).
    [[nodiscard]] bool jlinkSoftwarePresent() const;
    void connectJLinkUse(); // plan 0078
    // Plan 0078 (D9): J-Link was turned on without J-Link Software: the setup wizard at the
    // J-Link Software step (as from dependency.jlink_not_found).
    void openSetupAtJLinkStep();
    // Plan 0058 (C4): a new tab on Connect via J-Link with `profileId` preselected and the Connect
    // wizard (connection guide) for that device.
    void openJLinkTab(const QString& profileId);
    // The J-Link firmware update view is open (its probe is reserved): no connect / reconnect.
    [[nodiscard]] bool probeFirmwareShown() const;
    [[nodiscard]] bool overlayCurrent() const; // it belongs to the current tab
    void setOverlay(const QString& viewId);    // "" = none; the owner is the current tab
    void syncOverlay();                        // the report, the firmware update, the mode choice
    [[nodiscard]] QJsonArray tabsJson() const;

    AppOptions m_options;
    SettingsStore* m_settings = nullptr;      // child
    ShortcutRegistry* m_shortcuts = nullptr;  // child
    UiModeController* m_uiMode = nullptr;     // child (plan 0045)
    JLinkUseController* m_jlinkUse = nullptr; // child (plan 0078)
    PageRegistry m_pages;
    PageListModel* m_pageList = nullptr; // child
    // Destroyed after the tabs (the destructor closes them) and in reverse order: the scanner's
    // worker is joined before the registry goes away.
    std::unique_ptr<device::SessionRegistry> m_registry;
    std::unique_ptr<ProbeScanner> m_scanner;
    // Plan 0012: the Bluetooth host and scan (lazy, ADR-0228); destroyed after the tabs, before the
    // registry (its BleHost joins the BLE thread).
    std::unique_ptr<BleService> m_ble;
    // Plan 0042: the PC/SC backend and reader monitor (lazy); destroyed after the tabs (their
    // STICKER sessions use its backend), before the registry.
    std::unique_ptr<NfcService> m_nfc;
    StickerDatabaseService* m_stickers = nullptr; // child (plan 0068)
    // M4: filled by registerExtensions; the worker is joined before the registry goes away.
    WizardRegistry m_wizardRegistry;
    std::unique_ptr<IResultSound> m_resultSound; // never null
    std::unique_ptr<DiagWorker> m_diagWorker;
    // Plan 0052: the global wizards' host (per-tab ones are the tabs'); child, deleted first by
    // the destructor.
    WizardViewModel* m_globalWizard = nullptr;
    WizardLauncher* m_launcher = nullptr; // child
    ReportViewModel* m_report = nullptr;  // child
    // Console histories (plan 0005): saved when destroyed, after the tabs.
    std::unique_ptr<HistoryStore> m_history;
    DeviceTabListModel* m_tabs = nullptr;                         // child
    std::vector<std::pair<QString, QObject*>> m_globalViewModels; // children
    QPointer<LanguageManager> m_languageManager;                  // non-owning, owned by main()
    QPointer<QWindow> m_window;                       // non-owning, owned by the QML engine
    QMetaObject::Connection m_windowActiveConnection; // plan 0078: QWindow::activeChanged
    QVariantList m_availableLanguages;
    int m_currentTab = 0;        // a row of m_tabs (the Settings row too)
    int m_lastDeviceTab = 0;     // the device tab to return to from the Settings tab
    int m_pageShortcutCount = 0; // ADR-0459: "page.1" … (at most 9)
    QString m_settingsSection;
    int m_windowWidth = 1280;
    // Plan 0052: the open content view and the tab it belongs to (m_overlayTab; or the Settings
    // tab: m_overlayOnSettings).
    QString m_overlayId;
    QPointer<DeviceTabViewModel> m_overlayTab;
    bool m_overlayOnSettings = false;
    bool m_reducedMotion = false;
    bool m_quitPending = false;
    std::vector<Toast> m_visibleToasts;
    std::vector<QString> m_queuedToasts;
    std::uint64_t m_nextToastId = 1;
    QString m_jlinkLibraryPath;
    QString m_jlinkLibraryVersion;
    bool m_crashedLastRun = false;
    // Plan 0016: the network access of the update check (owned; destroyed after the service).
    std::unique_ptr<QNetworkAccessManager> m_network;
    UpdateService* m_updateService = nullptr; // child
    UpdateViewModel* m_update = nullptr;      // child
    // Plan 0036: child; deleted by the destructor after the tabs, before the registry and the
    // scanner (its reservation and scanner suspension); waits for a running update.
    ProbeFirmwareViewModel* m_probeFirmware = nullptr;
    // Plan 0044: remote flash requests download into the firmware cache (ADR-0037).
    std::unique_ptr<firmware::FirmwareCache> m_firmwareCache;
};

} // namespace hwio::gui
