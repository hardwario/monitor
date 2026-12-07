#include "pages/sticker_pages.h"

#include "sound/result_sound.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/sticker/saved_stickers_view_model.h"
#include "viewmodels/sticker/sticker_batch_view_model.h"
#include "viewmodels/sticker/sticker_templates_view_model.h"
#include "viewmodels/sticker/sticker_tools_view_model.h"
#include "viewmodels/sticker_commands_view_model.h"
#include "viewmodels/sticker_config_view_model.h"
#include "viewmodels/sticker_database_service.h"
#include "viewmodels/sticker_info_view_model.h"
#include "viewmodels/ui_mode.h"
#include "wizard/sticker_alarm_wizard.h"
#include "wizard/sticker_apply_template_wizard.h"
#include "wizard/sticker_key_change_wizard.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QtContainerFwd>
#include <QtCore/qttranslation.h>

namespace hwio::gui {

namespace {

QUrl qmlUrl(const char* file) {
    return {QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/") + QString::fromLatin1(file)};
}

// Plan 0043 (steps 1 and 2): the Tools page, the global page "STICKER templates" and their wizards.
void registerStickerToolPages(AppViewModel& app) {
    const QStringList nfc{DeviceTabViewModel::nfcTransport()};
    PageRegistry& pages = app.pageRegistry();
    StickerTemplatesViewModel::registerKeys(*app.settingsStore()); // sticker/templatesDir
    StickerBatchViewModel::registerKeys(*app.settingsStore());     // sticker/batchSound
    StickerDatabaseService::registerKeys(*app.settingsStore());    // sticker/logRetentionDays
    app.stickers()->setSettings(app.settingsStore());
    const auto folder = [&app] {
        return StickerTemplatesViewModel::directoryOf(app.settingsStore());
    };
    // ADR-0457 point 1: the Tools page; its tools are sub-pages with Back.
    pages.add(PageDescriptor{
        .id = QString::fromLatin1(StickerToolsViewModel::pageId),
        .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Tools"),
        .icon = QStringLiteral("more"),
        .qml = qmlUrl("sticker/tools/ToolsPage.qml"),
        .order = 63,
        .global = false,
        .needsOperations = false,
        .createViewModel = [&app, folder](DeviceTabViewModel* tab) -> QObject* {
            // Qt parent ownership: the tab.
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            auto* vm = new StickerToolsViewModel(
                tab, StickerToolsViewModel::Services{
                         .mode = app.uiMode(),
                         .templatesDir = folder,
                         .copy = [&app](const QString& text,
                                        const QString& toast) { app.copyToClipboard(text, toast); },
                         .batchSound =
                             [&app] {
                                 return app.settingsStore()
                                     ->value(QString::fromLatin1(StickerBatchViewModel::soundKey))
                                     .toBool();
                             },
                         // ADR-0469: the result sound (a no-op without Qt Multimedia).
                         .playSound =
                             [&app](const QString& kind) {
                                 app.resultSound().play(resultSoundKindOf(kind));
                             }});
            QObject::connect(&app, &AppViewModel::languageChanged, vm,
                             &StickerToolsViewModel::retranslate);
            return vm;
        },
        .transports = nfc});
    // ADR-0457 points 4 and 5: the global page "STICKER templates", a row like Settings; a
    // template's alarms on the global wizard instance.
    pages.add(PageDescriptor{.id = QString::fromLatin1(StickerTemplatesViewModel::pageId),
                             .titleSourceText = QT_TRANSLATE_NOOP("Pages", "STICKER templates"),
                             .icon = QStringLiteral("copy"),
                             .qml = qmlUrl("sticker/tools/TemplatesPage.qml"),
                             .order = 95,
                             .global = true,
                             .needsOperations = false,
                             .createViewModel = [&app](DeviceTabViewModel* /*tab*/) -> QObject* {
                                 // Qt parent ownership: the application view model.
                                 // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                                 auto* vm = new StickerTemplatesViewModel(app);
                                 QObject::connect(&app, &AppViewModel::languageChanged, vm,
                                                  &StickerTemplatesViewModel::retranslate);
                                 return vm;
                             },
                             .transports = {}});
    // Plan 0068 D1 (ADR-0457, ADR-0467): the global page "Saved STICKERs", next to the templates.
    pages.add(PageDescriptor{.id = QString::fromLatin1(SavedStickersViewModel::pageId),
                             .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Saved STICKERs"),
                             .icon = QStringLiteral("device"),
                             .qml = qmlUrl("sticker/tools/SavedStickersPage.qml"),
                             .order = 96,
                             .global = true,
                             .needsOperations = false,
                             .createViewModel = [&app](DeviceTabViewModel* /*tab*/) -> QObject* {
                                 // Qt parent ownership: the application view model.
                                 // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                                 auto* vm = new SavedStickersViewModel(*app.stickers(), &app);
                                 QObject::connect(&app, &AppViewModel::languageChanged, vm,
                                                  &SavedStickersViewModel::retranslate);
                                 return vm;
                             },
                             .transports = {}});
    registerStickerTemplateAlarmWizard(app, [&app]() -> StickerConfigViewModel* {
        auto* templates = qobject_cast<StickerTemplatesViewModel*>(
            app.globalPageViewModel(QString::fromLatin1(StickerTemplatesViewModel::pageId)));
        return templates != nullptr && templates->editing() ? templates->editor() : nullptr;
    });
    // Plan 0068 (ADR-0465): the alarms of the Batch tool's blank form.
    registerStickerBatchAlarmWizard(app, [](DeviceTabViewModel* tab) -> StickerConfigViewModel* {
        auto* tools = tab != nullptr ? qobject_cast<StickerToolsViewModel*>(tab->pageViewModel(
                                           QString::fromLatin1(StickerToolsViewModel::pageId)))
                                     : nullptr;
        return tools != nullptr && tools->batch() != nullptr ? tools->batch()->form() : nullptr;
    });
    registerStickerApplyTemplateWizard(app, folder); // ADR-0457 point 2
    registerStickerKeyChangeWizards(app);            // ADR-0457 point 3
}

} // namespace

void registerStickerPages(AppViewModel& app) {
    const QStringList nfc{DeviceTabViewModel::nfcTransport()};
    PageRegistry& pages = app.pageRegistry();
    pages.add(PageDescriptor{.id = QString::fromLatin1(StickerInfoViewModel::pageId),
                             .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Info"),
                             .icon = QStringLiteral("info"),
                             .qml = qmlUrl("sticker/InfoPage.qml"),
                             .order = 60,
                             .global = false,
                             .needsOperations = false,
                             .createViewModel = [&app](DeviceTabViewModel* tab) -> QObject* {
                                 // Qt parent ownership: the tab.
                                 // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                                 auto* vm = new StickerInfoViewModel(tab);
                                 QObject::connect(&app, &AppViewModel::languageChanged, vm,
                                                  &StickerInfoViewModel::changed);
                                 return vm;
                             },
                             .transports = nfc});
    pages.add(PageDescriptor{.id = QString::fromLatin1(StickerCommandsViewModel::pageId),
                             .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Commands"),
                             .icon = QStringLiteral("batch"),
                             .qml = qmlUrl("sticker/CommandsPage.qml"),
                             .order = 61,
                             .global = false,
                             .needsOperations = false,
                             .createViewModel = [&app](DeviceTabViewModel* tab) -> QObject* {
                                 // Qt parent ownership: the tab.
                                 // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                                 auto* vm = new StickerCommandsViewModel(tab);
                                 QObject::connect(&app, &AppViewModel::languageChanged, vm,
                                                  &StickerCommandsViewModel::retranslate);
                                 return vm;
                             },
                             .transports = nfc});
    pages.add(PageDescriptor{.id = QString::fromLatin1(StickerConfigViewModel::pageId),
                             .titleSourceText = QT_TRANSLATE_NOOP("Pages", "Configuration"),
                             .icon = QStringLiteral("settings"),
                             .qml = qmlUrl("sticker/ConfigPage.qml"),
                             .order = 62,
                             .global = false,
                             .needsOperations = false,
                             .createViewModel = [&app](DeviceTabViewModel* tab) -> QObject* {
                                 // Qt parent ownership: the tab.
                                 // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                                 auto* vm = new StickerConfigViewModel(tab);
                                 QObject::connect(&app, &AppViewModel::languageChanged, vm,
                                                  &StickerConfigViewModel::retranslate);
                                 return vm;
                             },
                             .transports = nfc});
    registerStickerAlarmWizard(app); // ADR-0411, ADR-0456
    registerStickerToolPages(app);   // plan 0043
    // The key file is needed by everyone who uses a STICKER: every mode (plan 0045 has no row for
    // it; implementation note of plan 0042).
    pages.addSettingsSection(
        SettingsSectionDescriptor{.id = QStringLiteral("sticker"),
                                  .titleSourceText = QT_TRANSLATE_NOOP("Pages", "STICKER"),
                                  .qml = qmlUrl("settings/StickerSection.qml"),
                                  .order = 45,
                                  .minimumMode = UiMode::Basic});
}

} // namespace hwio::gui
