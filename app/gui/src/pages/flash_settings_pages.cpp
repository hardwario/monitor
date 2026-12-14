#include "pages/flash_settings_pages.h"

#include "gui_log.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/nrfutil/nrfutil.h"
#include "pages/firmware_services.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/flash_view_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/settings_view_model.h"
#include "viewmodels/shortcut_registry.h"
#include "viewmodels/ui_mode.h"
#include "viewmodels/ui_mode_controller.h"
#include "wizard/flash_wizard.h"
#include "wizard/lrw_update_wizard.h"
#include "wizard/lte_update_wizard.h"

#include <QKeySequence>
#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QtCore/qttranslation.h>

#include <optional>

namespace hwio::gui {

namespace {

QUrl qmlUrl(const char* file) {
    return {QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/") + QString::fromLatin1(file)};
}

void logFailure(const char* what, const Status& status) {
    if (!status) {
        qCWarning(lcGui) << "Flash/Settings registration:" << what
                         << toQString(status.error().detail);
    }
}

} // namespace

void registerFlashAndSettingsPages(AppViewModel& app) {
    SettingsStore* settings = app.settingsStore();
    FirmwareServices::registerKeys(*settings);

    // Qt parent ownership: AppViewModel (deleted after the tabs and the global page view models).
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto* services = new FirmwareServices(
        FirmwareServices::Options{
            .settings = settings,
            .instanceRoot = app.sessionRegistry().options().instanceRoot,
            .cacheDirectory = {},
            .jlinkOptions = [&app] { return app.locatorOptions(); },
            .nrfUtilOptions =
                [settings] {
                    return nrfutil::defaultLocatorOptions(std::nullopt, settings->settings());
                },
            .isFlashPageVisible =
                [&app](const DeviceTabViewModel* tab) {
                    return app.globalPage().isEmpty() && app.currentTabViewModel() == tab &&
                           tab->currentPage() == FlashViewModel::pageId;
                },
            .uiLanguage = [&app] { return app.effectiveLanguage(); }},
        &app);
    QObject::connect(&app, &AppViewModel::languageChanged, services,
                     &FirmwareServices::retranslate);
    // Plan 0033 (ADR-0234): the LTE firmware update wizard shares the firmware services.
    registerLteUpdateWizard(app, *services);
    // Plan 0040 (ADR-0352): the LoRaWAN module wizard, opened by the Flash page.
    registerLrwUpdateWizard(app, *services);
    // Plan 0010 (0035): the guided flash of application firmware.
    registerFlashWizard(app, *services);

    PageRegistry& pages = app.pageRegistry();
    pages.add(PageDescriptor{
        .id = FlashViewModel::pageId,
        .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Flash"),
        .icon = QStringLiteral("flash"),
        .qml = qmlUrl("pages/FlashPage.qml"),
        .order = 20,
        .global = false,
        .needsOperations = true,
        .createViewModel = [services, mode = app.uiMode()](DeviceTabViewModel* tab) -> QObject* {
            // Qt parent ownership: the tab.
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            return new FlashViewModel(tab, *services, *mode);
        },
        .transports = {},
        .needsJLink = true}); // plan 0078 (D11)
    pages.add(PageDescriptor{.id = SettingsViewModel::pageId,
                             .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Settings"),
                             .icon = QStringLiteral("settings"),
                             .qml = qmlUrl("pages/SettingsPage.qml"),
                             .order = 100,
                             .global = true,
                             .needsOperations = false,
                             .createViewModel = [&app, services](DeviceTabViewModel*) -> QObject* {
                                 // Qt parent ownership: AppViewModel (contract).
                                 // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                                 return new SettingsViewModel(app, *services, *app.uiMode(), &app);
                             },
                             .transports = {}});

    // The sections of the Settings page (the Console section is 0005's, order 20).
    pages.addSettingsSection(
        SettingsSectionDescriptor{.id = QStringLiteral("general"),
                                  .titleSourceText = QT_TRANSLATE_NOOP("Pages", "General"),
                                  .qml = qmlUrl("settings/GeneralSection.qml"),
                                  .order = 10});
    pages.addSettingsSection(
        SettingsSectionDescriptor{.id = QStringLiteral("jlink"),
                                  .titleSourceText = QT_TRANSLATE_NOOP("Pages", "J-Link"),
                                  .qml = qmlUrl("settings/JLinkSection.qml"),
                                  .order = 30,
                                  // Plan 0045: every J-Link row is Advanced or Expert.
                                  .minimumMode = UiMode::Advanced,
                                  .needsJLink = true}); // plan 0078 (D11)
    pages.addSettingsSection(
        SettingsSectionDescriptor{.id = QStringLiteral("nrfutil"),
                                  .titleSourceText = QT_TRANSLATE_NOOP("Pages", "nRF Util"),
                                  .qml = qmlUrl("settings/NrfUtilSection.qml"),
                                  .order = 40,
                                  .minimumMode = UiMode::Advanced,
                                  .needsJLink = true}); // plan 0078 (D11)
    // Plan 0033 (ADR-0236), renamed by plan 0045 (ADR-0362): Expert (the support server), the
    // last before About, shown in Expert mode only.
    pages.addSettingsSection(
        SettingsSectionDescriptor{.id = QStringLiteral("expert"),
                                  .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Expert"),
                                  .qml = qmlUrl("settings/ExpertSection.qml"),
                                  .order = 80,
                                  .minimumMode = UiMode::Expert});
    pages.addSettingsSection(
        SettingsSectionDescriptor{.id = QStringLiteral("about"),
                                  .titleSourceText = QT_TRANSLATE_NOOP("Pages", "About"),
                                  .qml = qmlUrl("settings/AboutSection.qml"),
                                  .order = 90});

    // ADR-0051: page shortcuts (descriptions in the "Shortcuts" context, review S5).
    ShortcutRegistry* shortcuts = app.shortcuts();
    logFailure("flash.start",
               shortcuts->add(QStringLiteral("flash.start"),
                              QKeySequence(QStringLiteral("Ctrl+Return")), FlashViewModel::pageId,
                              QT_TRANSLATE_NOOP("Shortcuts", "Flash")));
    logFailure("flash.browse",
               shortcuts->add(QStringLiteral("flash.browse"),
                              QKeySequence(QStringLiteral("Ctrl+O")), FlashViewModel::pageId,
                              QT_TRANSLATE_NOOP("Shortcuts", "Choose a firmware file")));
}

} // namespace hwio::gui
