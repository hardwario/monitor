#include "viewmodels/sticker/sticker_tools_view_model.h"

#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/sticker/sticker_batch_view_model.h"
#include "viewmodels/sticker/sticker_debug_tools_view_model.h"
#include "viewmodels/sticker/sticker_history_view_model.h"
#include "viewmodels/sticker/sticker_lrw_keys_view_model.h"
#include "viewmodels/sticker/sticker_w1_slots_view_model.h"
#include "viewmodels/ui_mode.h"
#include "viewmodels/ui_mode_controller.h"

#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>

#include <utility>

namespace hwio::gui {

namespace {

const QString batchTool = QStringLiteral("batch");
const QString historyTool = QStringLiteral("history");
const QString debugTool = QStringLiteral("debug");
const QString w1Tool = QStringLiteral("w1");
const QString lrwKeysTool = QStringLiteral("lrw-keys");

} // namespace

StickerToolsViewModel::StickerToolsViewModel(DeviceTabViewModel* tab, Services services)
    : QObject(tab), m_tab(tab), m_services(std::move(services)) {
    const QString busyPage = QString::fromLatin1(pageId);
    // Qt parent ownership: this view model.
    // NOLINTBEGIN(cppcoreguidelines-owning-memory)
    m_batch = new StickerBatchViewModel(tab, busyPage, m_services.templatesDir,
                                        m_services.batchSound, this);
    m_history = new StickerHistoryViewModel(tab, busyPage, this);
    m_w1 = new StickerW1SlotsViewModel(tab, busyPage, this);
    m_lrwKeys = new StickerLrwKeysViewModel(tab, m_services.copy, this);
    m_debug = new StickerDebugToolsViewModel(tab, busyPage, this);
    // NOLINTEND(cppcoreguidelines-owning-memory)
    if (m_services.playSound) {
        connect(m_batch, &StickerBatchViewModel::soundRequested, this,
                [this](const QString& state) { m_services.playSound(state); });
    }
    if (m_services.mode != nullptr) {
        connect(m_services.mode, &UiModeController::modeChanged, this, [this] {
            if (m_current == debugTool && !debugToolsShown()) {
                m_debug->closeConsole();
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
        entry(batchTool, tr("Batch"),
              tr("Read every STICKER placed on the reader and export all configurations, or "
                 "change selected settings on each one."),
              QString()),
        entry(QStringLiteral("apply-template"), tr("Apply template"),
              tr("Write a configuration template to this STICKER after reviewing the differences."),
              QString::fromLatin1(applyTemplateWizardId)),
        entry(historyTool, tr("History"),
              tr("Download the measurement history, see it as charts and a table, export CSV."),
              QString()),
        entry(w1Tool, tr("1-Wire slots"),
              tr("Read the four slot ROMs, scan the 1-Wire bus, assign, clear or swap slots."),
              QString()),
        entry(lrwKeysTool, tr("LoRaWAN keys"),
              tr("Read the LoRaWAN keys of several STICKERs, export or copy them."), QString()),
        entry(QStringLiteral("change-key"), tr("Change secret key"),
              tr("Give the STICKER a new secret key; it is saved in Monitor first."),
              QString::fromLatin1(changeKeyWizardId)),
        entry(QStringLiteral("vendor-reset"), tr("Vendor reset"),
              tr("Wipe the STICKER with the vendor token and give it a new secret key."),
              QString::fromLatin1(vendorResetWizardId)),
    };
    if (debugToolsShown()) {
        list.append(entry(debugTool, tr("Debug tools"),
                          tr("Raw NFC console and claim tools (Expert mode)."), QString()));
    }
    return list;
}

QString StickerToolsViewModel::currentTitle() const {
    if (m_current == batchTool) {
        return tr("Batch");
    }
    if (m_current == historyTool) {
        return tr("History");
    }
    if (m_current == debugTool) {
        return tr("Debug tools");
    }
    if (m_current == w1Tool) {
        return tr("1-Wire slots");
    }
    if (m_current == lrwKeysTool) {
        return tr("LoRaWAN keys");
    }
    return tr("Tools");
}

void StickerToolsViewModel::openTool(const QString& toolId) {
    if (toolId != batchTool && toolId != historyTool && toolId != w1Tool && toolId != lrwKeysTool &&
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

QString StickerToolsViewModel::unsavedText() const { return m_w1->unsavedText(); }

void StickerToolsViewModel::discardChanges() { m_w1->revert(); }

void StickerToolsViewModel::retranslate() {
    emit toolsChanged();
    emit currentToolChanged();
    m_batch->retranslate();
    m_history->retranslate();
}

} // namespace hwio::gui
