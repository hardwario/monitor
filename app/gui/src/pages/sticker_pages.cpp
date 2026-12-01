#include "pages/sticker_pages.h"

#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/sticker_commands_view_model.h"
#include "viewmodels/sticker_config_view_model.h"
#include "viewmodels/sticker_info_view_model.h"
#include "viewmodels/ui_mode.h"
#include "wizard/sticker_alarm_wizard.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QtCore/qttranslation.h>

namespace hwio::gui {

namespace {

QUrl qmlUrl(const char* file) {
    return {QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/") + QString::fromLatin1(file)};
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
