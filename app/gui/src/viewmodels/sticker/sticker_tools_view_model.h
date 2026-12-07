#pragma once

// StickerToolsViewModel - the Tools page of a STICKER tab (plan/features/0043-sticker-nfc-gui-
// tools.md step 1 as amended 2026-12-01; ADR-0457 point 1, ADR-0455).
//
// The page lists the tools; a tool is a sub-page of Tools with Back (currentTool, "" = the list),
// or a wizard view of the tab ("Apply template", ADR-0457 point 2). Its state is kept per tab: the
// sub-page and its view model stay while another page or tab is shown, and a running batch scan
// or history download continues. The debug tools entry is shown in Expert mode only (ADR-0455; the
// debug tools themselves are plan 0043 step 9).
//
// Ownership: a page view model, child of its DeviceTabViewModel (Qt parent); the tool view models
// are its children. GUI thread only. Bounded: the fixed tool list.

#include "viewmodels/sticker/sticker_batch_view_model.h"
#include "viewmodels/sticker/sticker_debug_tools_view_model.h"
#include "viewmodels/sticker/sticker_history_view_model.h"
#include "viewmodels/sticker/sticker_lrw_keys_view_model.h"
#include "viewmodels/sticker/sticker_w1_slots_view_model.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration>

#include <filesystem>
#include <functional>

namespace hwio::gui {

class DeviceTabViewModel;
class UiModeController;

class StickerToolsViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    // [{id, title, description, wizard}] in the mode of the user; `wizard` = a wizard id.
    Q_PROPERTY(QVariantList tools READ tools NOTIFY toolsChanged)
    // "" (the list), "batch", "history", "w1", "lrw-keys", "debug".
    Q_PROPERTY(QString currentTool READ currentTool NOTIFY currentToolChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY currentToolChanged)
    Q_PROPERTY(hwio::gui::StickerBatchViewModel* batch READ batch CONSTANT)
    Q_PROPERTY(hwio::gui::StickerHistoryViewModel* history READ history CONSTANT)
    Q_PROPERTY(hwio::gui::StickerW1SlotsViewModel* w1 READ w1 CONSTANT)
    Q_PROPERTY(hwio::gui::StickerLrwKeysViewModel* lrwKeys READ lrwKeys CONSTANT)
    Q_PROPERTY(hwio::gui::StickerDebugToolsViewModel* debug READ debug CONSTANT)

public:
    static constexpr const char* pageId = "sticker-tools";
    static constexpr const char* applyTemplateWizardId = "sticker-apply-template";
    static constexpr const char* changeKeyWizardId = "sticker-change-key";
    static constexpr const char* vendorResetWizardId = "sticker-vendor-reset";

    struct Services {
        UiModeController* mode = nullptr; // outlives the tabs; may be null (no debug tools)
        std::function<std::filesystem::path()> templatesDir;
        // AppViewModel::copyToClipboard (the LoRaWAN keys' "Copy").
        std::function<void(const QString& text, const QString& toast)> copy;
        // Plan 0068: the setting sticker/batchSound (empty: off).
        std::function<bool()> batchSound;
        // ADR-0469: plays the sound of a batch row state ("written", "unchanged", "failed",
        // ...) - StickerBatchViewModel::soundRequested. Empty: silent.
        std::function<void(const QString& state)> playSound;
    };

    StickerToolsViewModel(DeviceTabViewModel* tab, Services services);

    [[nodiscard]] QVariantList tools() const;
    [[nodiscard]] QString currentTool() const { return m_current; }
    [[nodiscard]] QString currentTitle() const;
    [[nodiscard]] StickerBatchViewModel* batch() const { return m_batch; }
    [[nodiscard]] StickerHistoryViewModel* history() const { return m_history; }
    [[nodiscard]] StickerW1SlotsViewModel* w1() const { return m_w1; }
    [[nodiscard]] StickerLrwKeysViewModel* lrwKeys() const { return m_lrwKeys; }
    [[nodiscard]] StickerDebugToolsViewModel* debug() const { return m_debug; }
    // Unsaved changes of a tool (the 1-Wire slots): the question, "" = none; Discard reverts.
    [[nodiscard]] QString unsavedText() const;
    void discardChanges();
    // The debug tools entry is offered (Expert mode).
    [[nodiscard]] bool debugToolsShown() const;

    // A tool of the list (a sub-page); a wizard entry and an unknown id are ignored.
    Q_INVOKABLE void openTool(const QString& toolId);
    // Back to the list.
    Q_INVOKABLE void back();
    void retranslate();

signals:
    void toolsChanged();
    void currentToolChanged();

private:
    QPointer<DeviceTabViewModel> m_tab;
    Services m_services;
    StickerBatchViewModel* m_batch = nullptr;      // child
    StickerHistoryViewModel* m_history = nullptr;  // child
    StickerW1SlotsViewModel* m_w1 = nullptr;       // child
    StickerLrwKeysViewModel* m_lrwKeys = nullptr;  // child
    StickerDebugToolsViewModel* m_debug = nullptr; // child
    QString m_current;
};

} // namespace hwio::gui
