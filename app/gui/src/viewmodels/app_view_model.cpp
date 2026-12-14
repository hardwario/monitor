#include "viewmodels/app_view_model.h"

#include "gui_log.h"
#include "hwio/core/crash_handler.h"
#include "hwio/core/docs_urls.h"
#include "hwio/core/error.h"
#include "hwio/core/i18n.h"
#include "hwio/core/json.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "hwio/core/version.h"
#include "hwio/device/device_session.h"
#include "hwio/device/session_events.h"
#include "hwio/device/session_registry.h"
#include "hwio/diag/environment.h"
#include "hwio/firmware/firmware_cache.h"
#include "hwio/hw/ble/types.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/jlink/types.h"
#include "hwio/hw/nrfutil/nrfutil.h"
#include "hwio/remote/session_code.h"
#include "hwio/update/semver.h"
#include "language_manager.h"
#include "report_view_model.h"
#include "settings_store.h"
#include "sound/result_sound.h"
#include "system_preferences.h"
#include "update_service.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/flash_view_model.h"
#include "viewmodels/history_store.h"
#include "viewmodels/jlink_use_controller.h"
#include "viewmodels/page_list_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/probe_firmware_view_model.h"
#include "viewmodels/probe_picker_view_model.h"
#include "viewmodels/remote_join_view_model.h"
#include "viewmodels/settings_view_model.h"
#include "viewmodels/shortcut_registry.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "viewmodels/ui_mode_controller.h"
#include "viewmodels/update_view_model.h"
#include "wizard.h"
#include "wizard_launcher.h"
#include "wizard_view_model.h"
#include "workers/diag_worker.h"
#include "workers/probe_scanner.h"

#include <QByteArray>
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QKeySequence>
#include <QLatin1String>
#include <QList>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QMetaType>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QRect>
#include <QScreen>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QWindow>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>
#include <QtCore/qttranslation.h>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

const QString themeKey = QStringLiteral("ui/theme");
const QString geometryKey = QStringLiteral("ui/windowGeometry");
const QString lastTransportKey = QStringLiteral("ui/lastTransport");

constexpr int minWindowWidth = 960;
constexpr int minWindowHeight = 600;

QStringList languageCodes() {
    QStringList codes{QStringLiteral("system")};
    for (const i18n::LanguageInfo& info : i18n::supportedLanguages) {
        codes.append(toQString(info.code));
    }
    return codes;
}

void logFailure(const char* what, const Status& status) {
    if (!status) {
        qCWarning(lcGui) << "Could not store" << what << toQString(status.error().message)
                         << toQString(status.error().detail);
    }
}

// Plan 0052 (ADR-0387): the content views.
const QString reportView = QStringLiteral("report");
const QString probeFirmwareView = QStringLiteral("probeFirmware");

bool knownView(const QString& viewId) {
    static const QStringList ids{reportView, probeFirmwareView, QStringLiteral("join"),
                                 QStringLiteral("share"), AppViewModel::shortcutsView()};
    return ids.contains(viewId);
}

} // namespace

AppViewModel::AppViewModel(AppOptions options, QObject* parent)
    : QObject(parent), m_options(std::move(options)),
      // Qt parent ownership: the store, the shortcut registry, the scanner and the tab list are
      // children of this object (destroyed explicitly in the right order by the destructor).
      m_settings(new SettingsStore( // NOLINT(cppcoreguidelines-owning-memory)
          std::move(m_options.settings), this)),
      m_shortcuts(new ShortcutRegistry(this)), // NOLINT(cppcoreguidelines-owning-memory)
      // Plan 0045: the user mode (read after registerShellKeys, below).
      m_uiMode(new UiModeController(*m_settings, this)), // NOLINT(cppcoreguidelines-owning-memory)
      // Plan 0078 (D1, D2): the quick lookup is called live (file system only, no library load).
      m_jlinkUse(new JLinkUseController( // NOLINT(cppcoreguidelines-owning-memory)
          *m_settings, [this] { return jlinkSoftwarePresent(); }, this)),
      m_pageList(new PageListModel(m_pages, this)), // NOLINT(cppcoreguidelines-owning-memory)
      m_registry(std::make_unique<device::SessionRegistry>(m_options.registry)),
      m_scanner(std::make_unique<ProbeScanner>(m_options.registry.instanceRoot,
                                               m_options.registry.lockDirectory,
                                               m_options.scanInterval)),
      m_ble(m_options.bluetooth ? std::make_unique<BleService>(m_options.bleApiFactory) : nullptr),
      m_nfc(m_options.nfc ? std::make_unique<NfcService>(m_options.nfcApiFactory) : nullptr),
      // Plan 0068: the database of saved STICKERs. Qt parent ownership: a child.
      m_stickers(new StickerDatabaseService( // NOLINT(cppcoreguidelines-owning-memory)
          m_options.stickerDatabase, this)),
      m_resultSound(std::make_unique<SilentResultSound>()),
      m_diagWorker(std::make_unique<DiagWorker>()),
      m_globalWizard(new WizardViewModel( // NOLINT(cppcoreguidelines-owning-memory)
          m_wizardRegistry, this,
          [this](const QString& text) { copyToClipboard(text); })), // ADR-0202
      m_launcher(new WizardLauncher( // NOLINT(cppcoreguidelines-owning-memory)
          m_wizardRegistry, *m_globalWizard,
          [this](int index) {
              if (index >= 0) {
                  return m_tabs->at(index);
              }
              // Plan 0056 (D-12): from the Settings tab, the last device tab.
              DeviceTabViewModel* current = currentTabViewModel();
              return current != nullptr ? current : m_tabs->at(m_lastDeviceTab);
          },
          [this](const QString& text) { showToast(text); }, this)),
      m_report(new ReportViewModel( // NOLINT(cppcoreguidelines-owning-memory)
          *m_diagWorker,
          ReportViewModel::Hooks{.environment = [this] { return diagEnvironment(); },
                                 .tabs = [this] { return tabsJson(); },
                                 .language = [this] { return language(); },
                                 .toast = [this](const QString& text) { showToast(text); },
                                 .copy = [this](const QString& text) { copyToClipboard(text); },
                                 .openFolder = {}},
          this)),
      m_history(std::make_unique<HistoryStore>(m_options.registry.consoleDirectory)),
      m_tabs(new DeviceTabListModel(this)), // NOLINT(cppcoreguidelines-owning-memory)
      m_reducedMotion(reducedMotionRequested()) {
    m_availableLanguages.append(QVariantMap{{QStringLiteral("code"), QStringLiteral("system")},
                                            {QStringLiteral("nativeName"), QString()}});
    for (const i18n::LanguageInfo& info : i18n::supportedLanguages) {
        m_availableLanguages.append(
            QVariantMap{{QStringLiteral("code"), toQString(info.code)},
                        {QStringLiteral("nativeName"), toQString(info.nativeName)}});
    }

    registerShellKeys(*m_settings);
    // Plan 0045: the user mode, read before the extensions (the Settings and Flash view models use
    // it).
    m_uiMode->reload();
    // Plan 0078: J-Link use, read before the extensions and the first tab (they follow it).
    m_jlinkUse->reload();
    registerShellShortcuts();
    // Plan 0036 (ADR-0257): the J-Link firmware update. Qt parent ownership: a child, deleted by
    // the destructor after the tabs. Created before the extensions: the MCP controller (plan 0014)
    // installs its "AI assistant" check (setAiHoldsProbe) when it is registered.
    m_probeFirmware = new ProbeFirmwareViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        ProbeFirmwareContext{.registry = m_registry.get(),
                             .scanner = m_scanner.get(),
                             .locatorOptions = [this] { return locatorOptions(); },
                             .tabs =
                                 [this] {
                                     QList<DeviceTabViewModel*> tabs;
                                     for (int i = 0; i < m_tabs->count(); ++i) {
                                         tabs.append(m_tabs->at(i));
                                     }
                                     return tabs;
                                 },
                             .showToast = [this](const QString& text) { showToast(text); }},
        this);
    // The plans' pages, sections, keys and shortcuts: before the first tab exists (contract).
    if (m_options.registerExtensions) {
        m_options.registerExtensions(*this);
    }
    // Plan 0068 D22: a key file of plan 0042 still in the settings is imported once (before any
    // STICKER can be read and recorded).
    connect(m_stickers, &StickerDatabaseService::noticeShown, this,
            [this](const QString& text) { showToast(text); });
    connect(m_stickers, &StickerDatabaseService::toastRequested, this,
            [this](const QString& text) { showToast(text); });
    m_stickers->migrateKeyFile(*m_settings);
    // Ctrl+1, Ctrl+2, ... (ADR-0051; ADR-0459: the Nth page the current tab shows, in rail order -
    // "page.1" … "page.9", one per possible position).
    int perTabPages = 0;
    for (const PageDescriptor& page : m_pages.pages()) {
        m_shortcuts->setScopeTitle(page.id, page.titleSourceText);
        if (!page.global) {
            ++perTabPages;
        }
    }
    m_pageShortcutCount = std::min(perTabPages, 9);
    for (int number = 1; number <= m_pageShortcutCount; ++number) {
        logFailure(
            "page shortcut",
            m_shortcuts->add(
                QStringLiteral("page.%1").arg(number),
                QKeySequence(QStringLiteral("Ctrl+%1").arg(number)), ShortcutRegistry::globalScope,
                QT_TRANSLATE_NOOP("Shortcuts", "Show the page at this position in the rail")));
    }
    createGlobalPages();

    refreshCrashNotice();

    // Plan 0016 C1/C2: the update check (automatic check scheduled 10 s after the start, not in
    // development builds). Qt parent ownership: the service and the view model are children.
    m_network = std::make_unique<QNetworkAccessManager>();
    // update/includePrerelease defaults to on when this version is a pre-release (a release
    // candidate, not a development build).
    const update::SemVer running =
        update::SemVer::parse(hwio::buildInfo().version).value_or(update::SemVer{});
    UpdateService::registerKeys(*m_settings,
                                running.isPrerelease() && !update::isDevelopmentBuild(running));
    m_updateService = new UpdateService( // NOLINT(cppcoreguidelines-owning-memory)
        *m_settings, *m_network, UpdateService::Options{}, this);
    m_update = new UpdateViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        *m_updateService, *m_settings, {}, this);
    m_updateService->start();

    connect(m_probeFirmware, &ProbeFirmwareViewModel::changed, this, [this] {
        // The pickers show "Updating firmware…" for the reserved probe.
        for (int i = 0; i < m_tabs->count(); ++i) {
            m_tabs->at(i)->picker()->updateFromScanner();
        }
        probeUsageChanged(); // signal
        syncOverlay();       // plan 0052: its content view
        checkQuit();
    });
    // ADR-0261: a failed update cancels a pending quit (the error stays on screen).
    connect(m_probeFirmware, &ProbeFirmwareViewModel::quitCancelled, this,
            [this] { m_quitPending = false; });

    connect(m_scanner.get(), &ProbeScanner::scanned, this, &AppViewModel::onScan);
    connect(m_globalWizard, &WizardViewModel::handOff, this, &AppViewModel::onHandOff);
    connect(m_globalWizard, &WizardViewModel::openChanged, this, &AppViewModel::wizardsOpenChanged);
    connect(m_globalWizard, &WizardViewModel::handOffError, this, &AppViewModel::onHandOffError);
    // Plan 0052 (ADR-0387): the content views of the report, the J-Link firmware update and the
    // mode choice follow their view models; a global wizard closes a content view.
    connect(m_report, &ReportViewModel::changed, this, &AppViewModel::syncOverlay);
    connect(m_uiMode, &UiModeController::chosenChanged, this, &AppViewModel::syncOverlay);
    connectJLinkUse();
    connect(m_globalWizard, &WizardViewModel::openChanged, this, [this] {
        if (m_globalWizard->isOpen() && !overlayBusy()) {
            closeView();
        }
    });
    connect(m_settings, &SettingsStore::valueChanged, this, [this](const QString& key) {
        if (key == QStringLiteral("jlink/libraryPath")) {
            updateLocatorOptions();
        } else if (key == themeKey) {
            themeChanged(); // signal
        }
    });
    updateLocatorOptions();
    // The library path for the Settings placeholder (a file-system lookup, no library call).
    if (const auto location = jlink::locateLibrary(locatorOptions()); location) {
        m_jlinkLibraryPath = toQString(toUtf8(location->path));
    }

    // Plan 0053 (ADR-0388): every start opens one Choose device tab; tabs are not restored.
    (void)addTab(makeTab());
    // Plan 0052 (ADR-0359, ADR-0387): the mode choice before the first tab is used.
    syncOverlay();
}

AppViewModel::~AppViewModel() {
    // The update check before its network access manager (a member, destroyed before the
    // QObject children).
    for (QObject* update : std::array<QObject*, 2>{m_update, m_updateService}) {
        update->setParent(nullptr);
        const std::unique_ptr<QObject> owned(update);
    }
    m_update = nullptr;
    m_updateService = nullptr;
    // The global wizard first: its operation is cancelled (a tab's wizard closes in the tab's
    // shutdown()).
    if (m_globalWizard != nullptr) {
        m_globalWizard->setParent(nullptr);
        const std::unique_ptr<WizardViewModel> owned(m_globalWizard);
        m_globalWizard = nullptr;
    }
    // Tabs first: their sessions use the registry, their pickers the scanner.
    while (m_tabs->count() > 0) {
        std::unique_ptr<DeviceTabViewModel> tab = m_tabs->take(m_tabs->count() - 1);
        tab->shutdown();
    }
    // Then the remaining children that use the members (review S12): closed tabs still waiting
    // for their deleteLater() and the global page view models. The store, the shortcut registry
    // and the models are deleted by QObject after the members.
    const QObjectList current = children(); // a copy: setParent() changes children()
    for (QObject* child : current) {
        if (qobject_cast<DeviceTabViewModel*>(child) != nullptr) {
            child->setParent(nullptr);
            const std::unique_ptr<QObject> owned(child); // deleted now, not by QObject later
        }
    }
    for (auto& [pageId, viewModel] : m_globalViewModels) {
        if (viewModel != nullptr && viewModel->parent() == this) {
            viewModel->setParent(nullptr);
            const std::unique_ptr<QObject> owned(viewModel);
        }
        viewModel = nullptr;
    }
    // Plan 0036: after the tabs (they use it), before the members it reserves and suspends; waits
    // for a running update (it must not be interrupted).
    if (m_probeFirmware != nullptr) {
        m_probeFirmware->setParent(nullptr);
        const std::unique_ptr<ProbeFirmwareViewModel> owned(m_probeFirmware);
        m_probeFirmware = nullptr;
    }
    // The members follow: the scanner's worker is joined, then the registry is destroyed.
}

AppViewModel* AppViewModel::create(QQmlEngine* qmlEngine, QJSEngine* /*jsEngine*/) {
    auto* instance = QCoreApplication::instance()->findChild<AppViewModel*>(
        QString(), Qt::FindDirectChildrenOnly);
    if (instance != nullptr) {
        QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
        return instance;
    }
    qCWarning(lcGui) << "AppViewModel: no instance created by main(); using defaults";
    // Qt parent ownership: the engine owns this fallback instance.
    return new AppViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        AppOptions{.settings = std::nullopt,
                   .registry = device::RegistryOptions::defaults(),
                   .scanInterval = ProbeScanner::defaultInterval,
                   .registerExtensions = {},
                   .crashDirectory = {},
                   .stickerDatabase = {},
                   .jlinkSoftwarePresent = {},
                   .jlinkDetection = {}},
        qmlEngine);
}

void AppViewModel::registerShellKeys(SettingsStore& store) {
    const std::array keys{
        SettingKey{.path = QStringLiteral("ui/language"),
                   .type = QMetaType::QString,
                   .defaultValue = QStringLiteral("system"),
                   .validator = validators::oneOf(languageCodes())},
        SettingKey{.path = themeKey,
                   .type = QMetaType::QString,
                   .defaultValue = QStringLiteral("system"),
                   .validator =
                       validators::oneOf({QStringLiteral("system"), QStringLiteral("light"),
                                          QStringLiteral("dark")})},
        SettingKey{.path = geometryKey,
                   .type = QMetaType::QString,
                   .defaultValue = QString(),
                   .validator = validators::maxLength(1024)},
        // Plan 0078 (ADR-0506, D6): J-Link use; "" = not asked yet (J-Link on). ui/offerJLink:
        // the auto-detect offer ("Don't ask again" writes false).
        SettingKey{.path = JLinkUseController::useKey,
                   .type = QMetaType::QString,
                   .defaultValue = QString(),
                   .validator = validators::oneOf(
                       {QString(), JLinkUseController::onValue, JLinkUseController::offValue})},
        SettingKey{.path = JLinkUseController::offerKey,
                   .type = QMetaType::Bool,
                   .defaultValue = true,
                   .validator = {}},
        // Plan 0045 (ADR-0359): the user mode; "" = not chosen yet (the setup wizard asks it).
        SettingKey{.path = UiModeController::modeKey,
                   .type = QMetaType::QString,
                   .defaultValue = QString(),
                   .validator =
                       validators::oneOf({QString(), QStringLiteral("basic"),
                                          QStringLiteral("advanced"), QStringLiteral("expert")})},
        // Plan 0033 (ADR-0236): the rc.3 switch "Show expert maintenance actions", replaced by
        // Expert mode (ADR-0360); read only for the preselection of upgrading users (ADR-0362).
        SettingKey{.path = UiModeController::legacyExpertKey,
                   .type = QMetaType::Bool,
                   .defaultValue = false,
                   .validator = {}},
        // Plan 0044 (ADR-0330): the remote support relay; "" = https://terminal.hardwario.com.
        SettingKey{.path = toQString(remote::relayUrlSetting.path),
                   .type = QMetaType::QString,
                   .defaultValue = QString(),
                   .validator =
                       [](const QVariant& value) {
                           const QString text = value.toString();
                           return text.isEmpty() ||
                                  remote::parseRelayUrl(toStdString(text)).has_value();
                       }},
        // 0 = the profile's value (ADR-0052); for the speed 0 = automatic (ADR-0111).
        SettingKey{.path = QStringLiteral("jlink/speedKhz"),
                   .type = QMetaType::Int,
                   .defaultValue = 0,
                   .validator =
                       validators::intRange(device::minSpeedKhz, device::maxSpeedKhz, true)},
        SettingKey{.path = QStringLiteral("rtt/latencyMs"),
                   .type = QMetaType::Int,
                   .defaultValue = 0,
                   .validator =
                       validators::intRange(device::minLatencyMs, device::maxLatencyMs, true)},
        SettingKey{.path = QStringLiteral("rtt/autoReconnect"),
                   .type = QMetaType::Bool,
                   .defaultValue = true,
                   .validator = {}},
        SettingKey{.path = QStringLiteral("rtt/resetOnOpen"),
                   .type = QMetaType::Bool,
                   .defaultValue = false,
                   .validator = {}},
        // 0 = automatic (ADR-0111).
        SettingKey{.path = QStringLiteral("probes/*/speedKhz"),
                   .type = QMetaType::Int,
                   .defaultValue = 0,
                   .validator =
                       validators::intRange(device::minSpeedKhz, device::maxSpeedKhz, true)},
        SettingKey{.path = QStringLiteral("probes/*/latencyMs"),
                   .type = QMetaType::Int,
                   .defaultValue = 0,
                   .validator =
                       validators::intRange(device::minLatencyMs, device::maxLatencyMs, true)},
        SettingKey{.path = QStringLiteral("probes/*/autoReconnect"),
                   .type = QMetaType::Bool,
                   .defaultValue = true,
                   .validator = {}},
        SettingKey{.path = QStringLiteral("probes/*/resetOnOpen"),
                   .type = QMetaType::Bool,
                   .defaultValue = false,
                   .validator = {}},
        // Comma-separated serial numbers, most recent first (≤ 32 × 10 digits).
        SettingKey{.path = QStringLiteral("probes/recent"),
                   .type = QMetaType::QString,
                   .defaultValue = QString(),
                   .validator = validators::maxLength(512)},
        // Plan 0012 (ADR-0081, ADR-0229): the transport of a new tab, the Bluetooth defaults and
        // the options remembered per device (ble/<sanitised id>/..., ≤ 32, ble/recent).
        SettingKey{.path = lastTransportKey,
                   .type = QMetaType::QString,
                   .defaultValue = QStringLiteral("jlink"),
                   .validator = validators::oneOf({QStringLiteral("jlink"), QStringLiteral("ble"),
                                                   QStringLiteral("nfc")})}, // plan 0042
        SettingKey{.path = QStringLiteral("ble/autoReconnect"),
                   .type = QMetaType::Bool,
                   .defaultValue = false,
                   .validator = {}},
        SettingKey{.path = QStringLiteral("ble/*/autoReconnect"),
                   .type = QMetaType::Bool,
                   .defaultValue = false,
                   .validator = {}},
        SettingKey{.path = QStringLiteral("ble/*/logToFile"),
                   .type = QMetaType::Bool,
                   .defaultValue = true,
                   .validator = {}},
        // Comma-separated sanitised ids, most recent first (≤ 32 × ≤ 36 characters + commas).
        SettingKey{.path = QStringLiteral("ble/recent"),
                   .type = QMetaType::QString,
                   .defaultValue = QString(),
                   .validator = validators::maxLength(2048)},
    };
    store.registerKeys(keys);
}

void AppViewModel::registerShellShortcuts() {
    struct Shortcut {
        const char* id;
        const char* keys;
        const char* description;
    };
    // ADR-0051. Alternatives share the description (one row in the overlay).
    static constexpr std::array shortcuts{
        Shortcut{.id = "tab.new",
                 .keys = "Ctrl+T",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "New device tab")},
        Shortcut{.id = "tab.close",
                 .keys = "Ctrl+W",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Close the device tab")},
        Shortcut{.id = "tab.next",
                 .keys = "Ctrl+Tab",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Next tab")},
        Shortcut{.id = "tab.next.alt",
                 .keys = "Ctrl+PgDown",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Next tab")},
        Shortcut{.id = "tab.previous",
                 .keys = "Ctrl+Shift+Tab",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Previous tab")},
        Shortcut{.id = "tab.previous.alt",
                 .keys = "Ctrl+PgUp",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Previous tab")},
        Shortcut{.id = "settings.open",
                 .keys = "Ctrl+,",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Settings")},
        Shortcut{.id = "device.toggle",
                 .keys = "Ctrl+Shift+D",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Connect or disconnect")},
        Shortcut{.id = "device.reconnect",
                 .keys = "F4",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Reconnect")},
        Shortcut{.id = "help.shortcuts",
                 .keys = "F1",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Keyboard shortcuts")},
        Shortcut{.id = "help.shortcuts.alt",
                 .keys = "Ctrl+/",
                 .description = QT_TRANSLATE_NOOP("Shortcuts", "Keyboard shortcuts")},
    };
    for (const Shortcut& shortcut : shortcuts) {
        logFailure("shortcut",
                   m_shortcuts->add(QString::fromLatin1(shortcut.id),
                                    QKeySequence(QString::fromLatin1(shortcut.keys)),
                                    ShortcutRegistry::globalScope, shortcut.description));
    }
}

void AppViewModel::createGlobalPages() {
    for (const PageDescriptor& page : m_pages.pages()) {
        if (!page.global) {
            continue;
        }
        QObject* viewModel = page.createViewModel ? page.createViewModel(nullptr) : nullptr;
        if (viewModel != nullptr && viewModel->parent() == nullptr) {
            viewModel->setParent(this); // Qt parent ownership (contract: parent = AppViewModel)
        }
        m_globalViewModels.emplace_back(page.id, viewModel);
    }
}

void AppViewModel::setLanguageManager(LanguageManager* manager) {
    if (!m_languageManager.isNull()) {
        m_languageManager->disconnect(this);
    }
    m_languageManager = manager;
    if (!m_languageManager.isNull()) {
        connect(m_languageManager, &LanguageManager::languageChanged, this,
                &AppViewModel::languageChanged);
        connect(m_languageManager, &LanguageManager::languageChanged, this,
                &AppViewModel::retranslate);
    }
}

QString AppViewModel::version() { return toQString(hwio::buildInfo().version); }

void AppViewModel::refreshCrashNotice() {
    const bool crashed =
        !m_options.crashDirectory.empty() && crash::crashedLastRun(m_options.crashDirectory);
    if (crashed != m_crashedLastRun) {
        m_crashedLastRun = crashed;
        emit crashedLastRunChanged();
    }
    if (crashed) {
        qCWarning(lcGui) << "The previous run ended with a crash; crash files are in"
                         << QString::fromStdU16String(m_options.crashDirectory.u16string());
    }
}

void AppViewModel::reportCrash() {
    dismissCrashNotice();
    (void)openView(reportView);
}

void AppViewModel::dismissCrashNotice() {
    if (!m_options.crashDirectory.empty()) {
        crash::acknowledge(m_options.crashDirectory);
    }
    if (m_crashedLastRun) {
        m_crashedLastRun = false;
        emit crashedLastRunChanged();
    }
}

QString AppViewModel::buildInfo() {
    const BuildInfo info = hwio::buildInfo();
    return QStringLiteral("%1 · Qt %2 · %3")
        .arg(toQString(info.version), toQString(info.qtRuntime), toQString(info.compiler));
}

QString AppViewModel::language() const {
    return !m_languageManager.isNull() ? m_languageManager->language() : QStringLiteral("system");
}

QString AppViewModel::effectiveLanguage() const {
    return !m_languageManager.isNull() ? m_languageManager->effectiveLanguage()
                                       : QStringLiteral("en");
}

void AppViewModel::setLanguage(const QString& code) {
    if (m_languageManager.isNull()) {
        qCWarning(lcGui) << "setLanguage" << code << "ignored: no LanguageManager";
        return;
    }
    if (const Status status = m_languageManager->apply(code); !status) {
        qCWarning(lcGui) << "setLanguage" << code << "failed:" << toQString(status.error().message)
                         << toQString(status.error().detail);
    }
}

QString AppViewModel::theme() const { return m_settings->value(themeKey).toString(); }

void AppViewModel::setTheme(const QString& theme) {
    if (theme == this->theme()) {
        return;
    }
    if (const Status status = m_settings->setValue(themeKey, theme); !status) {
        qCWarning(lcGui) << "setTheme" << theme << "failed:" << toQString(status.error().detail);
        themeChanged(); // signal: QML shows the stored value again
    }
    // valueChanged -> themeChanged
}

void AppViewModel::setCurrentTab(int index) {
    if (index < 0 || index >= m_tabs->rowTotal()) {
        return;
    }
    // Plan 0052 (ADR-0387): the J-Link firmware update keeps its tab while it writes (the probe is
    // busy; the dialog could not be left either). Not when a tab was removed (m_currentTab = -1).
    if (index != m_currentTab && m_currentTab >= 0 && tabSwitchBlocked()) {
        return;
    }
    if (index < m_tabs->count()) {
        m_lastDeviceTab = index;
    }
    if (index != m_currentTab) {
        const QString page = globalPage();
        m_currentTab = index;
        currentTabChanged(); // signal
        if (page != globalPage()) {
            globalPageChanged(); // signal: the Settings tab became current or was left
        }
        // Plan 0052: a content view of another tab closes unless it runs an operation (then it
        // stays with its tab and is shown again on return).
        if (!m_overlayId.isEmpty() && !overlayCurrent() && !overlayBusy()) {
            closeView();
        }
        overlayViewChanged(); // signal: shown or hidden with its tab
    }
}

QString AppViewModel::globalPage() const {
    // 0021 (ADR-0172): the Settings tab hosts the global page; plan 0043: so does the STICKER
    // templates row.
    return m_tabs->globalAt(m_currentTab);
}

DeviceTabViewModel* AppViewModel::currentTabViewModel() const { return m_tabs->at(m_currentTab); }

bool AppViewModel::anyWizardOpen() const {
    if (m_globalWizard->isOpen()) {
        return true;
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (m_tabs->at(i)->wizard()->isOpen()) {
            return true;
        }
    }
    return false;
}

void AppViewModel::setWindowWidth(int width) {
    if (width == m_windowWidth) {
        return;
    }
    const bool compact = railCompact();
    m_windowWidth = width;
    if (compact != railCompact()) {
        railCompactChanged(); // signal
    }
}

void AppViewModel::setShortcutOverlayVisible(bool visible) {
    if (visible) {
        (void)openView(shortcutsView());
    } else if (m_overlayId == shortcutsView()) {
        closeView();
    }
}

// ---- content views (plan 0052, ADR-0387)
// ---------------------------------------------------------

QString AppViewModel::overlayView() const { return overlayCurrent() ? m_overlayId : QString(); }

bool AppViewModel::overlayCurrent() const {
    if (m_overlayId.isEmpty()) {
        return false;
    }
    if (m_overlayOnSettings) {
        return !globalPage().isEmpty();
    }
    return !m_overlayTab.isNull() && globalPage().isEmpty() &&
           currentTabViewModel() == m_overlayTab.data();
}

bool AppViewModel::tabSwitchBlocked() {
    if (m_overlayId != probeFirmwareView || !overlayBusy()) {
        return false;
    }
    showToast(tr("Wait until the J-Link firmware update has finished."));
    return true;
}

bool AppViewModel::probeFirmwareShown() const {
    return m_overlayId == probeFirmwareView && m_probeFirmware != nullptr &&
           m_probeFirmware->state() != ProbeFirmwareViewModel::Idle;
}

bool AppViewModel::overlayBusy() const {
    if (m_overlayId == reportView) {
        return m_report->isOpen() && (m_report->state() == QStringLiteral("collecting") ||
                                      m_report->state() == QStringLiteral("saving"));
    }
    if (m_overlayId == probeFirmwareView) {
        return m_probeFirmware != nullptr &&
               m_probeFirmware->state() == ProbeFirmwareViewModel::Updating;
    }
    return false;
}

void AppViewModel::setOverlay(const QString& viewId) {
    const bool shortcuts = shortcutOverlayVisible();
    m_overlayId = viewId;
    m_overlayOnSettings = !viewId.isEmpty() && !globalPage().isEmpty();
    m_overlayTab = viewId.isEmpty() || m_overlayOnSettings ? nullptr : currentTabViewModel();
    overlayViewChanged(); // signal
    if (shortcuts != shortcutOverlayVisible()) {
        shortcutOverlayVisibleChanged(); // signal
    }
}

bool AppViewModel::openView(const QString& viewId) {
    if (!knownView(viewId)) {
        return false;
    }
    if (!m_overlayId.isEmpty() && m_overlayId != viewId && overlayBusy()) {
        // The running view is shown instead (its tab becomes current).
        qCInfo(lcGui).noquote() << "View" << viewId << "refused:" << m_overlayId << "is busy";
        if (!overlayCurrent()) {
            if (m_overlayOnSettings) {
                openSettings();
            } else if (const int index = m_tabs->indexOf(m_overlayTab.data()); index >= 0) {
                setCurrentTab(index);
            }
        }
        return false;
    }
    if (m_overlayId == viewId) {
        if (!overlayCurrent() && !overlayBusy()) {
            setOverlay(viewId); // moves to the current tab
        }
        return true;
    }
    closeView();
    setOverlay(viewId);
    if (viewId == reportView && !m_report->isOpen()) {
        m_report->show(); // starts collecting
    }
    return true;
}

void AppViewModel::closeView() {
    const QString viewId = m_overlayId;
    if (viewId.isEmpty() ||
        (viewId == probeFirmwareView && overlayBusy())) { // the update must not be interrupted
        return;
    }
    setOverlay(QString());
    // The view's own close (each is a no-op when it has closed itself already).
    if (viewId == reportView && m_report->isOpen()) {
        m_report->close();
    } else if (viewId == probeFirmwareView && m_probeFirmware != nullptr &&
               m_probeFirmware->state() != ProbeFirmwareViewModel::Idle) {
        m_probeFirmware->cancel();
    }
}

void AppViewModel::syncOverlay() {
    // The report and the J-Link firmware update open and close themselves; the mode choice is
    // shown while the mode is not chosen.
    if (m_report->isOpen() && m_overlayId != reportView) {
        if (!openView(reportView)) {
            m_report->close(); // refused: another view runs an operation
        }
    } else if (!m_report->isOpen() && m_overlayId == reportView) {
        setOverlay(QString());
    }
    if (m_probeFirmware != nullptr) {
        const bool active = m_probeFirmware->state() != ProbeFirmwareViewModel::Idle;
        if (active && m_overlayId != probeFirmwareView) {
            if (!openView(probeFirmwareView)) {
                m_probeFirmware->cancel();
            }
        } else if (!active && m_overlayId == probeFirmwareView) {
            setOverlay(QString());
        }
    }
}

QStringList AppViewModel::toasts() const {
    QStringList texts;
    for (const Toast& toast : m_visibleToasts) {
        texts.append(toast.text);
    }
    return texts;
}

jlink::LocatorOptions AppViewModel::locatorOptions() const {
    return jlink::defaultLocatorOptions(std::nullopt, m_settings->settings());
}

void AppViewModel::updateLocatorOptions() { m_scanner->setLocatorOptions(locatorOptions()); }

// ---- tabs -------------------------------------------------------------------------------------

std::unique_ptr<DeviceTabViewModel> AppViewModel::makeTab() {
    TabContext context;
    context.registry = m_registry.get();
    context.settings = m_settings;
    context.pages = &m_pages;
    context.scanner = m_scanner.get();
    context.ble = m_ble.get();
    context.tabUsingBleDevice = [this](const QString& id, const DeviceTabViewModel* self) {
        return tabUsingBleDevice(id, self);
    };
    context.bleOtherProgram = [this](const QString& id) { return bleOtherProgram(id); };
    context.locatorOptions = [this] { return locatorOptions(); };
    context.tabUsingProbe = [this](std::uint32_t serial, const DeviceTabViewModel* self) {
        return tabUsingProbe(serial, self);
    };
    context.showToast = [this](const QString& text) { showToast(text); };
    context.copyToClipboard = [this](const QString& text, const QString& toast) {
        copyToClipboard(text, toast);
    };
    context.openWizard = [this](const QString& wizardId, DeviceTabViewModel* tab, bool fromRemote) {
        (void)m_launcher->openForTab(wizardId, tab, ErrorInfo(), fromRemote);
    };
    context.wizards = &m_wizardRegistry;
    context.probeFirmware = m_probeFirmware;
    if (!m_firmwareCache) {
        m_firmwareCache =
            std::make_unique<firmware::FirmwareCache>(firmware::FirmwareCache::defaultDirectory());
    }
    context.firmwareCache = m_firmwareCache.get();
    // Plan 0042: NFC and the STICKER tabs.
    context.nfc = m_nfc.get();
    context.stickers = m_stickers;
    context.tabUsingNfcReader = [this](const QString& reader, const DeviceTabViewModel* self) {
        return tabUsingNfcReader(reader, self);
    };
    context.nfcReaderHeld = [this](const QString& reader) { return nfcReaderHeld(reader); };
    context.nfcReaderHoldChanged = [this] { refreshNfcWatches(); };
    context.stickerTab = [this](std::uint32_t serial, const DeviceTabViewModel* self) {
        return stickerTab(serial, self);
    };
    context.newStickerTab = [this]() -> DeviceTabViewModel* {
        return m_tabs->canAdd() ? addTab(makeTab()) : nullptr;
    };
    context.openJLinkTab = [this](const QString& profileId) { openJLinkTab(profileId); };
    context.jlinkEnabled = [this] { return m_jlinkUse->enabled(); }; // plan 0078
    context.showTab = [this](DeviceTabViewModel* tab) {
        if (const int index = m_tabs->indexOf(tab); index >= 0) {
            setCurrentTab(index);
        }
    };
    return std::make_unique<DeviceTabViewModel>(std::move(context), nullptr);
}

DeviceTabViewModel* AppViewModel::addTab(std::unique_ptr<DeviceTabViewModel> tab) {
    DeviceTabViewModel* raw = tab.get();
    const QString globalCurrent = m_tabs->globalAt(m_currentTab);
    if (!m_tabs->append(std::move(tab))) {
        return nullptr;
    }
    if (!globalCurrent.isEmpty()) {
        // 0021 review F2: the new device row was inserted before the global rows; the current
        // one stays current (its index moved); a following setCurrentTab() notifies the change.
        m_currentTab = m_tabs->globalRow(globalCurrent);
    }
    connect(raw, &DeviceTabViewModel::configurationChanged, this, [this] {
        // Other pickers show "In use (tab N)" for this probe now.
        for (int i = 0; i < m_tabs->count(); ++i) {
            m_tabs->at(i)->picker()->updateFromScanner();
        }
        probeUsageChanged(); // signal
    });
    connect(raw, &DeviceTabViewModel::tabActivationRequested, this, &AppViewModel::setCurrentTab);
    // Plan 0042: the NFC pickers show "In use (tab N)" for the reader of a STICKER session.
    connect(raw->sticker(), &StickerTabViewModel::changed, this, [this, raw] {
        for (int i = 0; i < m_tabs->count(); ++i) {
            DeviceTabViewModel* tab = m_tabs->at(i);
            if (tab != raw && tab->nfcPicker()->active()) {
                tab->nfcPicker()->update();
            }
        }
    });
    connect(raw, &DeviceTabViewModel::closeReady, this, [this, raw] {
        if (const int index = m_tabs->indexOf(raw); index >= 0) {
            removeTab(index);
        }
    });
    connect(raw, &DeviceTabViewModel::busyChanged, this, [this] { checkQuit(); });
    // Plan 0052 (ADR-0386): the tab's wizard. Opened or asked for again: its tab is shown with the
    // wizard view.
    WizardViewModel* wizard = raw->wizard();
    connect(wizard, &WizardViewModel::handOff, this, &AppViewModel::onHandOff);
    connect(wizard, &WizardViewModel::handOffError, this, &AppViewModel::onHandOffError);
    const auto showWizard = [this, raw] {
        if (!raw->wizard()->isOpen()) {
            return;
        }
        if (const int index = m_tabs->indexOf(raw); index >= 0) {
            setCurrentTab(index);
        }
        if (overlayCurrent() && !overlayBusy()) {
            closeView(); // the wizard is not hidden under a content view
        }
        raw->setCurrentPage(DeviceTabViewModel::wizardPageId());
    };
    connect(wizard, &WizardViewModel::openChanged, this, showWizard);
    connect(wizard, &WizardViewModel::openChanged, this, &AppViewModel::wizardsOpenChanged);
    connect(wizard, &WizardViewModel::raiseRequested, this, showWizard);
    return raw;
}

QUrl AppViewModel::relayUrl() const { return remote::configuredRelayUrl(m_settings->settings()); }

QVariantMap AppViewModel::checkJoinInput(const QString& text) const {
    return RemoteJoinViewModel::checkJoinInput(text, relayUrl());
}

bool AppViewModel::joinRemoteSession(const QString& text, bool allowForeignRelay) {
    auto target = remote::parseJoinInput(toStdString(text));
    if (!target) {
        return false;
    }
    QUrl relay = relayUrl();
    if (target->relay && !remote::sameRelay(*target->relay, relay)) {
        if (!allowForeignRelay) {
            return false;
        }
        relay = *target->relay;
    }
    DeviceTabViewModel* tab = currentTabViewModel();
    if (tab == nullptr || !tab->choosing()) {
        if (!m_tabs->canAdd()) {
            showToast(tr("Close a tab first: at most %1 device tabs can be open.").arg(maxTabs()));
            return false;
        }
        tab = addTab(makeTab());
        if (tab == nullptr) {
            return false;
        }
        setCurrentTab(m_tabs->indexOf(tab));
    }
    if (!tab->configureRemote(toQString(target->code.text()), relay)) {
        return false;
    }
    qCInfo(lcGui) << "Remote: joining session" << toQString(target->code.text()) << relay.host();
    tab->connectDevice();
    return true;
}

void AppViewModel::newTab() {
    if (!m_tabs->canAdd() || tabSwitchBlocked()) { // plan 0052: no tab is added meanwhile
        return;
    }
    if (addTab(makeTab()) != nullptr) {
        setCurrentTab(m_tabs->count() - 1);
    }
}

void AppViewModel::showChooseDevice() {
    if (tabSwitchBlocked()) {
        return;
    }
    DeviceTabViewModel* tab = currentTabViewModel();
    if (tab == nullptr || !tab->choosing()) {
        if (!m_tabs->canAdd()) {
            showToast(tr("Close a tab first: at most %1 device tabs can be open.").arg(maxTabs()));
            return;
        }
        tab = addTab(makeTab());
        if (tab == nullptr) {
            return;
        }
    }
    tab->showDefaultLocalTransport();
    setCurrentTab(m_tabs->indexOf(tab));
}

bool AppViewModel::jlinkSoftwarePresent() const {
    // Plan 0078 (D1, D2): the quick lookup, called live (file system only, no library load).
    if (m_options.jlinkSoftwarePresent) {
        return m_options.jlinkSoftwarePresent();
    }
    return jlink::locateLibrary(locatorOptions()).has_value();
}

void AppViewModel::connectJLinkUse() {
    // Plan 0078 (ADR-0507): the tabs follow J-Link use (Choose device, the rail); D9: turned on
    // without J-Link Software, the setup wizard opens at its step.
    connect(m_jlinkUse, &JLinkUseController::enabledChanged, this, [this] {
        for (int i = 0; i < m_tabs->count(); ++i) {
            m_tabs->at(i)->onJLinkUseChanged();
        }
    });
    connect(m_jlinkUse, &JLinkUseController::softwareNeeded, this,
            &AppViewModel::openSetupAtJLinkStep);
}

void AppViewModel::openSetupAtJLinkStep() {
    // SetupWizard::startStepFor: dependency.jlink_not_found starts at the J-Link Software step.
    if (!m_launcher->open(QStringLiteral("first-run-setup"),
                          ErrorInfo(makeError(ErrorCode::DependencyJLinkNotFound)))) {
        qCInfo(lcGui) << "JLinkUse: the setup wizard could not be opened";
    }
}

void AppViewModel::openJLinkTab(const QString& profileId) {
    // Plan 0058 (C4, D17): a new tab on Connect via J-Link with the device preselected, and the
    // Connect wizard with its connection guide.
    if (!m_tabs->canAdd() || tabSwitchBlocked()) {
        showToast(tr("Close a tab first: no more tabs can be opened."));
        return;
    }
    DeviceTabViewModel* tab = addTab(makeTab());
    if (tab == nullptr) {
        return;
    }
    (void)tab->chooseJLinkDevice(profileId);
    const int index = m_tabs->indexOf(tab);
    setCurrentTab(index);
    if (m_launcher->canOpen(QStringLiteral("connect-device"))) {
        (void)m_launcher->start(QStringLiteral("connect-device"), index,
                                QVariantMap{{QStringLiteral("profile"), profileId}});
    }
}

DeviceTabViewModel* AppViewModel::appendTab() {
    return m_tabs->canAdd() ? addTab(makeTab()) : nullptr;
}

void AppViewModel::closeTab(int index, bool force) {
    if (const QString global = m_tabs->globalAt(index); !global.isEmpty()) {
        closeGlobal(global); // 0021 (ADR-0172), plan 0043
        return;
    }
    DeviceTabViewModel* tab = m_tabs->at(index);
    if (tab == nullptr) {
        return;
    }
    if (tab->isBusy()) {
        if (!force) {
            // The tab itself, not its index: tabs may move while the dialog is open (S6).
            closeConfirmationNeeded(tab, tab->busyConfirmText()); // signal
        } else {
            tab->cancelBusy(true); // closes on closeReady
        }
        return;
    }
    if (!force) {
        if (const QString unsaved = tab->unsavedChangesText(); !unsaved.isEmpty()) {
            discardConfirmationNeeded(tab, unsaved); // signal (plan 0042, ADR-0456)
            return;
        }
    }
    removeTab(index);
}

void AppViewModel::discardAndCloseTab(DeviceTabViewModel* tab) {
    const int index = m_tabs->indexOf(tab);
    if (index < 0) {
        return;
    }
    tab->discardUnsavedChanges(); // cancels the alarm wizard, reverts the form
    closeTab(index, false);
}

void AppViewModel::closeTabObject(DeviceTabViewModel* tab, bool force) {
    const int index = m_tabs->indexOf(tab);
    if (index >= 0) {
        closeTab(index, force);
    }
}

void AppViewModel::removeTab(int index) {
    std::unique_ptr<DeviceTabViewModel> tab = m_tabs->take(index);
    if (!tab) {
        return;
    }
    tab->disconnect(this);
    tab->wizard()->disconnect(this);
    // Plan 0052: the content view of this tab closes with it; one running an operation moves to
    // the tab shown next.
    const bool reownView = !m_overlayId.isEmpty() && !m_overlayOnSettings &&
                           m_overlayTab.data() == tab.get() && overlayBusy();
    if (!m_overlayId.isEmpty() && !m_overlayOnSettings && m_overlayTab.data() == tab.get() &&
        !reownView) {
        closeView();
    }
    // shutdown() closes the tab's wizard first, while the tab and its session still exist
    // (review V2): the wizard holds the tab as QPointer, but its operation runs on the session.
    tab->shutdown();
    // Deleted later, after QML has destroyed its delegates (they were scheduled for deletion by
    // the row removal, before this). The call may also come from the tab's own signal or from a
    // QML handler inside its delegate. Qt parent ownership until then (also when the event loop
    // does not run again).
    tab->setParent(this);
    const bool heldReader = tab->holdsNfcReader();
    tab.release()->deleteLater();
    if (heldReader) {
        refreshNfcWatches(); // plan 0043 (merge 2026-12-02): its tool's hold ends with it
    }

    // A global row was current: its index moved by one (plan 0043: there may be several).
    const QString globalCurrent = m_tabs->globalAt(m_currentTab - 1);
    if (m_tabs->count() == 0) {
        (void)addTab(makeTab()); // the last tab leaves one empty Choose device tab
    }
    int current = m_currentTab;
    if (index < current) {
        --current;
    }
    if (index < m_lastDeviceTab) {
        --m_lastDeviceTab;
    }
    m_lastDeviceTab = std::clamp(m_lastDeviceTab, 0, m_tabs->count() - 1);
    current = !globalCurrent.isEmpty() ? m_tabs->globalRow(globalCurrent)
                                       : std::clamp(current, 0, m_tabs->count() - 1);
    m_currentTab = -1; // force the notification: another tab is at the index now
    setCurrentTab(current);
    if (reownView) {
        m_overlayOnSettings = !globalPage().isEmpty();
        m_overlayTab = m_overlayOnSettings ? nullptr : currentTabViewModel();
        overlayViewChanged(); // signal
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        m_tabs->at(i)->picker()->updateFromScanner();
    }
    probeUsageChanged(); // signal
}

void AppViewModel::nextTab() {
    // 0021 (ADR-0172): the Settings tab is cycled like any tab.
    const int rows = m_tabs->rowTotal();
    if (rows > 1) {
        setCurrentTab((m_currentTab + 1) % rows);
    }
}

void AppViewModel::previousTab() {
    const int rows = m_tabs->rowTotal();
    if (rows > 1) {
        setCurrentTab((m_currentTab + rows - 1) % rows);
    }
}

void AppViewModel::showPageNumber(int number) {
    // ADR-0459: the device tab the page would be shown in (from Settings: the last device tab).
    DeviceTabViewModel* tab = globalPage().isEmpty()
                                  ? currentTabViewModel()
                                  : m_tabs->at(std::clamp(m_lastDeviceTab, 0, m_tabs->count() - 1));
    if (tab == nullptr) {
        return;
    }
    if (const QString pageId = tab->pageAt(number); !pageId.isEmpty()) {
        showPage(pageId);
    }
}

void AppViewModel::showPage(const QString& pageId) {
    // Plan 0052: a page of the rail replaces a content view of this tab (not while it runs an
    // operation).
    if (overlayCurrent()) {
        if (overlayBusy()) {
            return;
        }
        closeView();
    }
    if (!globalPage().isEmpty()) {
        // A per-tab page from the Settings tab: back to the last device tab.
        setCurrentTab(std::clamp(m_lastDeviceTab, 0, m_tabs->count() - 1));
    }
    DeviceTabViewModel* const current = currentTabViewModel();
    if (current != nullptr && pageId == DeviceTabViewModel::wizardPageId()) {
        // Plan 0052 (ADR-0386): the rail's "Wizard" entry, also while choosing a device.
        current->setCurrentPage(pageId);
        return;
    }
    if (DeviceTabViewModel* tab = current; tab != nullptr && !tab->choosing()) {
        // Plan 0012: a page the tab cannot use says why.
        if (const QString reason = tab->pageDisabledReason(pageId); !reason.isEmpty()) {
            showToast(reason);
            return;
        }
        tab->setCurrentPage(pageId);
    }
}

void AppViewModel::openGlobalPage(const QString& pageId) {
    // 0021 (ADR-0172): Settings is a tab; plan 0043 (ADR-0457): so is every other global page.
    const PageDescriptor* page = m_pages.find(pageId);
    if (page == nullptr || !page->global) {
        return;
    }
    if (pageId == QLatin1String("settings")) {
        openSettings();
        return;
    }
    if (m_currentTab != m_tabs->globalRow(pageId) && tabSwitchBlocked()) { // plan 0052
        return;
    }
    m_tabs->openGlobal(pageId, page->titleSourceText);
    setCurrentTab(m_tabs->globalRow(pageId));
}

void AppViewModel::closeGlobalPage() {
    // The current global page; Settings when none is current (0021).
    const QString current = globalPage();
    closeGlobal(current.isEmpty() ? QStringLiteral("settings") : current);
}

void AppViewModel::closeGlobal(const QString& pageId) {
    if (pageId == QLatin1String("settings")) {
        closeSettings();
        return;
    }
    const int row = m_tabs->globalRow(pageId);
    if (row < 0) {
        return;
    }
    const QString current = globalPage();
    m_tabs->closeGlobal(pageId);
    if (current == pageId) {
        m_currentTab = -1; // force the notification
        setCurrentTab(std::clamp(m_lastDeviceTab, 0, m_tabs->count() - 1));
        globalPageChanged(); // signal
    } else if (!current.isEmpty()) {
        m_currentTab = m_tabs->globalRow(current); // its row moved
        currentTabChanged();                       // signal
    } else if (m_currentTab > row) {
        --m_currentTab;
        currentTabChanged(); // signal
    }
}

void AppViewModel::openSettings(const QString& sectionId, const QString& rowId) {
    if (m_currentTab != m_tabs->settingsRow() && tabSwitchBlocked()) { // plan 0052
        return;
    }
    m_tabs->openSettings();
    setCurrentTab(m_tabs->settingsRow());
    // Plan 0045 (ADR-0361): a section or row hidden by the mode is shown for this visit.
    if (auto* settings =
            qobject_cast<SettingsViewModel*>(globalPageViewModel(SettingsViewModel::pageId));
        settings != nullptr) {
        settings->openAt(sectionId, rowId);
    }
    m_settingsSection = sectionId;
    settingsSectionRequested(sectionId); // signal: the page scrolls to the section
}

void AppViewModel::closeSettings() {
    if (!m_tabs->settingsOpen()) {
        return;
    }
    const bool wasCurrent = m_currentTab == m_tabs->settingsRow();
    const QString current = globalPage();
    m_tabs->closeSettings();
    m_settingsSection.clear();
    if (wasCurrent) {
        m_currentTab = -1; // force the notification
        setCurrentTab(std::clamp(m_lastDeviceTab, 0, m_tabs->count() - 1));
        globalPageChanged(); // signal
    } else if (!current.isEmpty()) {
        m_currentTab = m_tabs->globalRow(current); // plan 0043: another global row moved
        currentTabChanged();                       // signal
    }
}

QObject* AppViewModel::globalPageViewModel(const QString& pageId) const {
    const auto it = std::ranges::find_if(
        m_globalViewModels, [&pageId](const auto& entry) { return entry.first == pageId; });
    return it == m_globalViewModels.end() ? nullptr : it->second;
}

void AppViewModel::toggleConnection() const {
    if (probeFirmwareShown()) { // plan 0052: its probe is reserved for the update
        return;
    }
    if (DeviceTabViewModel* tab = currentTabViewModel(); tab != nullptr && !tab->choosing()) {
        tab->connection()->toggleConnection();
    }
}

void AppViewModel::reconnect() const {
    if (probeFirmwareShown()) { // plan 0052
        return;
    }
    if (DeviceTabViewModel* tab = currentTabViewModel(); tab != nullptr && !tab->choosing()) {
        tab->reconnect();
    }
}

ProbePickerViewModel* AppViewModel::makeProbePicker(QObject* parent) {
    // Qt parent ownership: `parent` (the wizard).
    auto* picker = new ProbePickerViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        m_scanner.get(), [this](std::uint32_t serial) { return tabUsingProbe(serial, nullptr); },
        parent);
    picker->setReservedCheck([this](std::uint32_t serial) { return m_registry->reserved(serial); });
    picker->setWizardMode(true);
    connect(this, &AppViewModel::probeUsageChanged, picker,
            &ProbePickerViewModel::updateFromScanner);
    return picker;
}

int AppViewModel::tabUsingProbe(std::uint32_t serial, const DeviceTabViewModel* self) const {
    for (int i = 0; i < m_tabs->count(); ++i) {
        const DeviceTabViewModel* tab = m_tabs->at(i);
        if (tab != self && !tab->choosing() && tab->probeSerial() == serial) {
            return i;
        }
    }
    return -1;
}

int AppViewModel::tabUsingBleDevice(const QString& deviceId, const DeviceTabViewModel* self) const {
    for (int i = 0; i < m_tabs->count(); ++i) {
        const DeviceTabViewModel* tab = m_tabs->at(i);
        if (tab != self && !tab->choosing() && tab->isBle() &&
            ble::sameDeviceId(toStdString(tab->bleDeviceId()), toStdString(deviceId))) {
            return i;
        }
    }
    return -1;
}

int AppViewModel::tabUsingNfcReader(const QString& reader, const DeviceTabViewModel* self) const {
    for (int i = 0; i < m_tabs->count(); ++i) {
        const DeviceTabViewModel* tab = m_tabs->at(i);
        if (tab != self && tab->sticker()->sessionReader() == reader) {
            return i;
        }
    }
    return -1;
}

bool AppViewModel::nfcReaderHeld(const QString& reader) const {
    if (reader.isEmpty()) {
        return false;
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (m_tabs->at(i)->holdsNfcReader(reader)) {
            return true;
        }
    }
    return false;
}

void AppViewModel::refreshNfcWatches() {
    for (int i = 0; i < m_tabs->count(); ++i) {
        m_tabs->at(i)->sticker()->refreshWatch();
    }
}

DeviceTabViewModel* AppViewModel::stickerTab(std::uint32_t serial,
                                             const DeviceTabViewModel* self) const {
    for (int i = 0; i < m_tabs->count(); ++i) {
        DeviceTabViewModel* tab = m_tabs->at(i);
        if (tab != self && !tab->choosing() && tab->isNfc() && tab->sticker()->serial() == serial) {
            return tab;
        }
    }
    return nullptr;
}

QString AppViewModel::bleOtherProgram(const QString& deviceId) const {
    const device::BleUse use = m_registry->bleInUse(toStdString(deviceId));
    if (use.session != nullptr || !use.otherProcess) {
        return {};
    }
    // As the probe picker: "hwio, PID 1234".
    return QStringLiteral("%1, PID %2")
        .arg(toQString(use.otherProcess->app))
        .arg(use.otherProcess->pid);
}

void AppViewModel::saveState() { saveGeometry(); }

void AppViewModel::attachWindow(QWindow* window) {
    disconnect(m_windowActiveConnection); // a window attached before
    m_window = window;
    if (window == nullptr) {
        return;
    }
    // Plan 0078 (D18, R5): the auto-detect watcher looks for J-Link Software again whenever the
    // window becomes active.
    m_windowActiveConnection = connect(window, &QWindow::activeChanged, this, [this] {
        if (!m_window.isNull() && m_window->isActive()) {
            windowActivated(); // signal
        }
    });
    const QByteArray stored =
        QByteArray::fromBase64(m_settings->value(geometryKey).toString().toLatin1());
    const QJsonObject object = QJsonDocument::fromJson(stored).object();
    const QRect rect(
        object.value(QStringLiteral("x")).toInt(), object.value(QStringLiteral("y")).toInt(),
        object.value(QStringLiteral("w")).toInt(), object.value(QStringLiteral("h")).toInt());
    if (object.value(QStringLiteral("v")).toInt() != 1 || rect.width() < minWindowWidth ||
        rect.height() < minWindowHeight) {
        return; // the QML defaults (1280 × 800)
    }
    // Only when the window would be visible on a screen that is connected now.
    const bool onScreen = std::ranges::any_of(QGuiApplication::screens(), [&rect](QScreen* screen) {
        return screen->availableGeometry().intersects(rect.adjusted(0, 0, 0, -rect.height() + 40));
    });
    if (onScreen) {
        window->setGeometry(rect);
    } else {
        window->resize(rect.size());
    }
    if (object.value(QStringLiteral("maximized")).toBool()) {
        window->setWindowStates(Qt::WindowMaximized);
    }
}

void AppViewModel::saveGeometry() {
    if (m_window.isNull() || m_settings->readOnly()) {
        return;
    }
    const bool maximized = (m_window->windowStates() & Qt::WindowMaximized) != 0;
    // A maximized window keeps the previous normal geometry when one is stored.
    QRect rect = m_window->geometry();
    if (maximized) {
        const QJsonObject previous =
            QJsonDocument::fromJson(
                QByteArray::fromBase64(m_settings->value(geometryKey).toString().toLatin1()))
                .object();
        if (previous.value(QStringLiteral("v")).toInt() == 1) {
            rect = QRect(previous.value(QStringLiteral("x")).toInt(),
                         previous.value(QStringLiteral("y")).toInt(),
                         previous.value(QStringLiteral("w")).toInt(),
                         previous.value(QStringLiteral("h")).toInt());
        }
    }
    const QJsonObject object{{QStringLiteral("v"), 1},
                             {QStringLiteral("x"), rect.x()},
                             {QStringLiteral("y"), rect.y()},
                             {QStringLiteral("w"), std::max(rect.width(), minWindowWidth)},
                             {QStringLiteral("h"), std::max(rect.height(), minWindowHeight)},
                             {QStringLiteral("maximized"), maximized}};
    const QString text =
        QString::fromLatin1(QJsonDocument(object).toJson(QJsonDocument::Compact).toBase64());
    logFailure("ui/windowGeometry", m_settings->setValue(geometryKey, text));
}

void AppViewModel::activateWindow() {
    if (m_window.isNull()) {
        return;
    }
    if ((m_window->windowStates() & Qt::WindowMinimized) != 0) {
        m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized);
    }
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

// ---- quit -------------------------------------------------------------------------------------

bool AppViewModel::canQuit() {
    // Plan 0036: an update in progress must not be interrupted; quit when it has finished (the
    // dialog says so).
    if (m_probeFirmware != nullptr && m_probeFirmware->updating()) {
        m_quitPending = true;
        m_probeFirmware->setQuitPending(true);
        return false;
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        const DeviceTabViewModel* tab = m_tabs->at(i);
        if (tab->isBusy()) {
            quitConfirmationNeeded(tab->busyConfirmText()); // signal
            return false;
        }
    }
    // Plan 0042 (amendment 2026-12-01 point 8): unsaved STICKER configuration changes ask on quit
    // only (switching tabs and opening Settings keep the form and do not ask).
    if (const QString unsaved = unsavedChangesQuitText(); !unsaved.isEmpty()) {
        quitDiscardConfirmationNeeded(unsaved); // signal
        return false;
    }
    saveState();
    return true;
}

void AppViewModel::cancelOperationsAndQuit() {
    m_quitPending = true;
    for (int i = 0; i < m_tabs->count(); ++i) {
        m_tabs->at(i)->cancelBusy(false);
    }
    checkQuit();
}

void AppViewModel::discardChangesAndQuit() {
    for (int i = 0; i < m_tabs->count(); ++i) {
        m_tabs->at(i)->discardUnsavedChanges(); // cancels the alarm wizard, reverts the form
    }
    // The normal quit path: a page that became busy meanwhile still asks.
    if (canQuit()) {
        quitRequested(); // signal
    }
}

QString AppViewModel::unsavedChangesQuitText() const {
    QString first;
    int count = 0;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (const QString text = m_tabs->at(i)->unsavedChangesText(); !text.isEmpty()) {
            if (count == 0) {
                first = text;
            }
            ++count;
        }
    }
    if (count > 1) {
        return tr("Several STICKER tabs have configuration changes that are not saved. Discard "
                  "them?");
    }
    return first;
}

void AppViewModel::checkQuit() {
    if (!m_quitPending) {
        return;
    }
    if (m_probeFirmware != nullptr && m_probeFirmware->updating()) {
        return; // plan 0036: quit when the J-Link firmware update has finished
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (m_tabs->at(i)->isBusy()) {
            return;
        }
    }
    m_quitPending = false;
    // Plan 0042 (point 8): a cancelled save (or another tab) can leave unsaved changes; quitting
    // asks about them first. [Stay] leaves nothing pending.
    if (const QString unsaved = unsavedChangesQuitText(); !unsaved.isEmpty()) {
        if (m_probeFirmware != nullptr) {
            m_probeFirmware->setQuitPending(false);
        }
        quitDiscardConfirmationNeeded(unsaved); // signal
        return;
    }
    saveState();
    quitRequested(); // signal
}

// ---- toasts, misc -----------------------------------------------------------------------------

void AppViewModel::showToast(const QString& text) {
    if (text.isEmpty()) {
        return;
    }
    if (m_visibleToasts.size() >= maxVisibleToasts) {
        if (m_queuedToasts.size() >= maxQueuedToasts) {
            m_queuedToasts.erase(m_queuedToasts.begin()); // bounded: drop the oldest
        }
        m_queuedToasts.push_back(text);
        return;
    }
    const std::uint64_t id = m_nextToastId++;
    m_visibleToasts.push_back(Toast{.id = id, .text = text});
    QTimer::singleShot(toastDuration, this, [this, id] { expireToast(id); });
    toastsChanged(); // signal
}

void AppViewModel::expireToast(std::uint64_t id) {
    std::erase_if(m_visibleToasts, [id](const Toast& toast) { return toast.id == id; });
    toastsChanged(); // signal
    if (!m_queuedToasts.empty()) {
        const QString next = m_queuedToasts.front();
        m_queuedToasts.erase(m_queuedToasts.begin());
        showToast(next);
    }
}

int AppViewModel::stepValue(int value, int step, int direction, int minimum, int maximum) {
    if (step <= 0 || direction == 0) {
        return std::clamp(value, minimum, maximum);
    }
    // Floor / ceiling division that also works for negative values.
    const auto floorDiv = [](int a, int b) { return (a / b) - ((a % b != 0 && a < 0) ? 1 : 0); };
    const auto ceilDiv = [](int a, int b) { return (a / b) + ((a % b != 0 && a > 0) ? 1 : 0); };
    const long long next = direction > 0
                               ? (static_cast<long long>(floorDiv(value, step)) + 1) * step
                               : (static_cast<long long>(ceilDiv(value, step)) - 1) * step;
    return static_cast<int>(std::clamp<long long>(next, minimum, maximum));
}

void AppViewModel::copyToClipboard(const QString& text, const QString& toast) {
    if (text.isEmpty()) {
        return; // nothing to copy: no toast (ADR-0202)
    }
    if (QClipboard* clipboard = QGuiApplication::clipboard(); clipboard != nullptr) {
        clipboard->setText(text);
    }
    showToast(toast.isEmpty() ? tr("Copied to clipboard.") : toast);
}

void AppViewModel::onScan(const ProbeScan& scan) {
    const QString path = scan.libraryPath.empty() ? QString() : toQString(toUtf8(scan.libraryPath));
    const QString version = scan.libraryVersion != 0
                                ? toQString(jlink::formatLibraryVersion(scan.libraryVersion))
                                : QString();
    if (path != m_jlinkLibraryPath || version != m_jlinkLibraryVersion) {
        m_jlinkLibraryPath = path;
        m_jlinkLibraryVersion = version;
        jlinkLibraryChanged(); // signal
    }
}

diag::EnvironmentContext AppViewModel::jlinkPresenceEnvironment() const {
    return m_options.jlinkDetection.environment ? m_options.jlinkDetection.environment()
                                                : diagEnvironment();
}

std::unique_ptr<diag::IUsbHotplugMonitor> AppViewModel::makeUsbHotplugMonitor() const {
    return m_options.jlinkDetection.monitor ? m_options.jlinkDetection.monitor()
                                            : diag::platformUsbHotplugMonitor();
}

diag::EnvironmentContext AppViewModel::diagEnvironment() const {
    diag::EnvironmentContext context;
    context.jlink = locatorOptions();
    context.nrfutil = nrfutil::defaultLocatorOptions(std::nullopt, m_settings->settings());
    context.settingsDir = Settings::defaultFilePath().parent_path();
    context.logDir = log::defaultLogDirectory();
    context.instanceRoot = m_options.registry.instanceRoot;
    context.lockDirectory = m_options.registry.lockDirectory;
    // Plan 0060 B5 (ADR-0428), plan 0069 F5: the firmware status and string each tab's session
    // read when it opened its probe (every GUI J-Link session belongs to a tab), so that
    // `probe-firmware` reports the GUI's own probe instead of "in use". The checks run on another
    // thread: the lookup gets a copy taken here, on the GUI thread, never the sessions themselves.
    std::vector<std::pair<std::uint32_t, diag::OwnProbeFirmware>> ownFirmware;
    for (int i = 0; i < m_tabs->count(); ++i) {
        const device::DeviceSession* session = m_tabs->at(i)->session();
        if (session == nullptr || !session->probeFirmwareNotice()) {
            continue;
        }
        const std::uint32_t serial = session->probe().serialNumber;
        if (serial != 0) {
            const device::ProbeFirmwareNotice& notice = *session->probeFirmwareNotice();
            ownFirmware.emplace_back(serial, diag::OwnProbeFirmware{
                                                 .status = notice.status,
                                                 .firmware = notice.probeFirmware,
                                             });
        }
    }
    context.ownSessionFirmware =
        [ownFirmware = std::move(ownFirmware)](
            std::uint32_t serial) -> std::optional<diag::OwnProbeFirmware> {
        const auto it = std::ranges::find(ownFirmware, serial,
                                          &std::pair<std::uint32_t, diag::OwnProbeFirmware>::first);
        if (it == ownFirmware.end()) {
            return std::nullopt;
        }
        return it->second;
    };
    // Plan 0068 E2: the Doctor checks of the database of saved STICKERs use the app's one host.
    if (m_stickers != nullptr) {
        context.stickers = m_stickers->host();
    }
    return context;
}

namespace {

// Plan 0037: the QML topic ids of docsLink() - the kebab-case names of hwio::DocsTopic.
struct DocsTopicId {
    std::u16string_view id;
    DocsTopic topic = DocsTopic::Monitor;
};
constexpr std::array docsTopicIds{
    DocsTopicId{.id = u"monitor", .topic = DocsTopic::Monitor},
    DocsTopicId{.id = u"install", .topic = DocsTopic::Install},
    DocsTopicId{.id = u"install-jlink", .topic = DocsTopic::InstallJLink},
    DocsTopicId{.id = u"install-usb-linux", .topic = DocsTopic::InstallUsbLinux},
    DocsTopicId{.id = u"install-nrf-util", .topic = DocsTopic::InstallNrfUtil},
    DocsTopicId{.id = u"getting-started", .topic = DocsTopic::GettingStarted},
    DocsTopicId{.id = u"console", .topic = DocsTopic::Console},
    DocsTopicId{.id = u"console-batch", .topic = DocsTopic::ConsoleBatch},
    DocsTopicId{.id = u"flashing", .topic = DocsTopic::Flashing},
    DocsTopicId{.id = u"flashing-lte", .topic = DocsTopic::FlashingLte},
    DocsTopicId{.id = u"flashing-recover", .topic = DocsTopic::FlashingRecover},
    DocsTopicId{.id = u"bluetooth", .topic = DocsTopic::Bluetooth},
    DocsTopicId{.id = u"bluetooth-pairing", .topic = DocsTopic::BluetoothPairing},
    DocsTopicId{.id = u"sticker-nfc", .topic = DocsTopic::StickerNfc},
    DocsTopicId{.id = u"sticker-nfc-key-file", .topic = DocsTopic::StickerNfcKeyFile},
    DocsTopicId{.id = u"sticker-firmware-update", .topic = DocsTopic::StickerFirmwareUpdate},
    DocsTopicId{.id = u"troubleshooting", .topic = DocsTopic::Troubleshooting},
    DocsTopicId{.id = u"trouble-no-probe", .topic = DocsTopic::TroubleNoProbe},
    DocsTopicId{.id = u"trouble-probe-busy", .topic = DocsTopic::TroubleProbeBusy},
    DocsTopicId{.id = u"trouble-no-power", .topic = DocsTopic::TroubleNoPower},
    DocsTopicId{.id = u"trouble-no-console", .topic = DocsTopic::TroubleNoConsole},
    DocsTopicId{.id = u"trouble-flashing", .topic = DocsTopic::TroubleFlashing},
    DocsTopicId{.id = u"trouble-other-connector", .topic = DocsTopic::TroubleOtherConnector},
    DocsTopicId{.id = u"trouble-nrf-util", .topic = DocsTopic::TroubleNrfUtil},
    DocsTopicId{.id = u"trouble-bluetooth", .topic = DocsTopic::TroubleBluetooth},
    DocsTopicId{.id = u"privacy", .topic = DocsTopic::Privacy},
    DocsTopicId{.id = u"privacy-report", .topic = DocsTopic::PrivacyReport},
    DocsTopicId{.id = u"cli", .topic = DocsTopic::Cli},
    DocsTopicId{.id = u"cli-migration", .topic = DocsTopic::CliMigration},
    DocsTopicId{.id = u"mcp", .topic = DocsTopic::Mcp},
};
static_assert(docsTopicIds.size() == static_cast<std::size_t>(DocsTopic::Mcp) + 1,
              "every DocsTopic has a QML id");

} // namespace

QString AppViewModel::documentationUrl() const {
    // Plan 0037 (ADR-0247): computed on demand, so a language switch applies at the next click.
    return docsUrl(DocsTopic::Monitor, effectiveLanguage()).toString();
}

void AppViewModel::openDocumentation() const {
    QDesktopServices::openUrl(QUrl(documentationUrl()));
}

QString AppViewModel::docsLink(const QString& topicId) const {
    DocsTopic topic = DocsTopic::Monitor; // unknown id: the index page
    for (const DocsTopicId& entry : docsTopicIds) {
        if (QStringView(entry.id) == topicId) {
            topic = entry.topic;
            break;
        }
    }
    return docsUrl(topic, effectiveLanguage()).toString();
}

QString AppViewModel::errorDocsLink(const QString& errorId) const {
    return errorDocsUrl(toStdString(errorId), effectiveLanguage()).toString();
}

QJsonArray AppViewModel::tabsJson() const {
    QJsonArray tabs;
    for (int i = 0; i < m_tabs->count(); ++i) {
        const DeviceTabViewModel* tab = m_tabs->at(i);
        if (tab == nullptr || tab->choosing()) {
            continue;
        }
        QJsonObject json;
        json.insert(QStringLiteral("profile"), tab->profileId());
        json.insert(QStringLiteral("target"), tab->consoleTargetId());
        json.insert(QStringLiteral("serialNumber"),
                    static_cast<qint64>(tab->probeSerial().value_or(0)));
        json.insert(QStringLiteral("state"), tab->connection()->stateKind());
        tabs.append(json);
    }
    return tabs;
}

void AppViewModel::onHandOff(const QString& action, DeviceTabViewModel* tab) {
    qCInfo(lcGui).noquote() << "Wizard hand-off:" << action;
    if (action.startsWith(QStringLiteral("open-settings"))) {
        // "open-settings[:<section>]" (0021: the Settings tab scrolls to the section).
        const qsizetype colon = action.indexOf(QLatin1Char(':'));
        openSettings(colon >= 0 ? action.mid(colon + 1) : QString());
        return;
    }
    if (tab == nullptr) {
        return;
    }
    if (const int index = m_tabs->indexOf(tab); index >= 0) {
        setCurrentTab(index);
    }
    if (action.startsWith(QStringLiteral("open-wizard:"))) {
        // Plan 0010 (0035): "open-wizard:<id>" opens another wizard on the same tab once the
        // handing-off wizard has closed (it emits finished() right after the hand-off).
        openChainedWizard(action.mid(action.indexOf(QLatin1Char(':')) + 1), tab, ErrorInfo());
        return;
    }
    if (action == QStringLiteral("open-console")) {
        if (tab->state() == DeviceTabViewModel::Disconnected) {
            tab->connectDevice(); // also promotes a wizard's probe-only session
        }
        showPage(QStringLiteral("console"));
    } else if (action.startsWith(QStringLiteral("open-flash-page"))) {
        showPage(QStringLiteral("flash"));
        // Plan 0033 (ADR-0236): "open-flash-page:recover:<target>" (target.protected) shows
        // [Recover…] for that MCU once, Maintenance unfolded.
        const QStringList parts = action.split(QLatin1Char(':'));
        if (parts.size() == 3 && parts.at(1) == QStringLiteral("recover")) {
            if (auto* flash =
                    qobject_cast<FlashViewModel*>(tab->pageViewModel(FlashViewModel::pageId))) {
                flash->revealRecover(parts.at(2));
            }
        }
    }
}

void AppViewModel::onHandOffError(const ErrorInfo& error, DeviceTabViewModel* tab) {
    // ADR-0297: the wizard the error names opens with the error as context (its start step or
    // topic), once the handing-off wizard has closed.
    const QString wizardId = error.wizard();
    qCInfo(lcGui).noquote() << "Wizard hand-off:" << wizardId << "for" << error.code();
    if (wizardId.isEmpty() || !m_wizardRegistry.has(wizardId)) {
        return;
    }
    if (tab != nullptr) {
        if (const int index = m_tabs->indexOf(tab); index >= 0) {
            setCurrentTab(index);
        }
    }
    openChainedWizard(wizardId, tab, error);
}

void AppViewModel::openChainedWizard(const QString& wizardId, DeviceTabViewModel* tab,
                                     const ErrorInfo& context) {
    const WizardDescriptor* descriptor = m_wizardRegistry.find(wizardId);
    if (descriptor == nullptr) {
        return;
    }
    // ADR-0300 (plan 0056 D-8: per tab): a per-tab wizard on the same tab takes over the wizards'
    // session and the wizard view; a global one (setup) does not, so the closing wizard's tab
    // restores its page and releases the session.
    if (descriptor->perTab && tab != nullptr) {
        tab->setWizardChainPending(true);
    }
    QMetaObject::invokeMethod(
        this,
        [this, wizardId, context, hadTab = tab != nullptr,
         target = QPointer<DeviceTabViewModel>(tab)] {
            if (hadTab && target.isNull()) {
                return; // review 0009 F6: the source tab is gone: nothing opens
            }
            DeviceTabViewModel* on = target.isNull() ? currentTabViewModel() : target.data();
            (void)m_launcher->openForTab(wizardId, on, context);
            if (!target.isNull()) {
                // Opened: nothing more; failed: the page comes back, the session is released.
                target->setWizardChainPending(false);
            }
        },
        Qt::QueuedConnection);
}

void AppViewModel::retranslate() {
    m_uiMode->retranslate();
    m_jlinkUse->retranslate();
    m_stickers->retranslate();
    m_update->retranslate();
    m_pageList->retranslate();
    m_tabs->retranslate();
    m_shortcuts->retranslate();
    for (int i = 0; i < m_tabs->count(); ++i) {
        m_tabs->at(i)->retranslate();
    }
}

void AppViewModel::setResultSound(std::unique_ptr<IResultSound> sound) {
    m_resultSound = sound ? std::move(sound) : std::make_unique<SilentResultSound>();
}

} // namespace hwio::gui
