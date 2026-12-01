#include "viewmodels/sticker/sticker_tools_view_model.h"

#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/sticker/sticker_batch_view_model.h"
#include "viewmodels/sticker/sticker_history_view_model.h"
#include "viewmodels/ui_mode.h"
#include "viewmodels/ui_mode_controller.h"

#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QVariantList>
#include <QVariantMap>

#include <utility>

namespace hwio::gui {

namespace {

const QString batchTool = QStringLiteral("batch");
const QString historyTool = QStringLiteral("history");
const QString debugTool = QStringLiteral("debug");

} // namespace

StickerToolsViewModel::StickerToolsViewModel(DeviceTabViewModel* tab, Services services)
    : QObject(tab), m_tab(tab), m_services(std::move(services)) {
    const QString busyPage = QString::fromLatin1(pageId);
    // Qt parent ownership: this view model.
    // NOLINTBEGIN(cppcoreguidelines-owning-memory)
    m_batch = new StickerBatchViewModel(tab, busyPage, m_services.templatesDir, this);
    m_history = new StickerHistoryViewModel(tab, busyPage, this);
    // NOLINTEND(cppcoreguidelines-owning-memory)
    if (m_services.mode != nullptr) {
        connect(m_services.mode, &UiModeController::modeChanged, this, [this] {
            if (m_current == debugTool && !debugToolsShown()) {
                back();
            }
            emit toolsChanged();
        });
    }
}

bool StickerToolsViewModel::debugToolsShown() const {
    return m_services.mode != nullptr && m_services.mode->mode() == UiMode::Expert;
}

QVariantList StickerToolsViewModel::tools() const {
    const auto entry = [](const QString& id, const QString& title, const QString& description,
                          const QString& wizard) {
        return QVariantMap{{QStringLiteral("id"), id},
                           {QStringLiteral("title"), title},
                           {QStringLiteral("description"), description},
                           {QStringLiteral("wizard"), wizard}};
    };
    QVariantList list{
        entry(batchTool, tr("Scan many"),
              tr("Read every STICKER placed on the reader, optionally apply a template to each, "
                 "and export all configurations."),
              QString()),
        entry(QStringLiteral("apply-template"), tr("Apply template"),
              tr("Write a configuration template to this STICKER after reviewing the differences."),
              QString::fromLatin1(applyTemplateWizardId)),
        entry(historyTool, tr("History"),
              tr("Download the measurement history, see it as charts and a table, export CSV."),
              QString()),
    };
    if (debugToolsShown()) {
        list.append(entry(debugTool, tr("Debug tools"),
                          tr("Raw NFC console and claim tools (Expert mode)."), QString()));
    }
    return list;
}

QString StickerToolsViewModel::currentTitle() const {
    if (m_current == batchTool) {
        return tr("Scan many");
    }
    if (m_current == historyTool) {
        return tr("History");
    }
    if (m_current == debugTool) {
        return tr("Debug tools");
    }
    return tr("Tools");
}

void StickerToolsViewModel::openTool(const QString& toolId) {
    if (toolId != batchTool && toolId != historyTool &&
        (toolId != debugTool || !debugToolsShown())) {
        return;
    }
    if (toolId == batchTool) {
        m_batch->refreshTemplates();
    }
    if (toolId != m_current) {
        m_current = toolId;
        emit currentToolChanged();
    }
}

void StickerToolsViewModel::back() {
    if (!m_current.isEmpty()) {
        m_current.clear();
        emit currentToolChanged();
    }
}

void StickerToolsViewModel::retranslate() {
    emit toolsChanged();
    emit currentToolChanged();
    m_batch->retranslate();
    m_history->retranslate();
}

} // namespace hwio::gui
