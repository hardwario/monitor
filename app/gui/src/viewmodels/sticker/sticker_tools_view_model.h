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

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration>

#include <filesystem>
#include <functional>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerBatchViewModel;
class StickerHistoryViewModel;
class UiModeController;

class StickerToolsViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    // [{id, title, description, wizard}] in the mode of the user; `wizard` = a wizard id.
    Q_PROPERTY(QVariantList tools READ tools NOTIFY toolsChanged)
    // "" (the list), "batch", "history", "debug".
    Q_PROPERTY(QString currentTool READ currentTool NOTIFY currentToolChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY currentToolChanged)
    Q_PROPERTY(hwio::gui::StickerBatchViewModel* batch READ batch CONSTANT)
    Q_PROPERTY(hwio::gui::StickerHistoryViewModel* history READ history CONSTANT)

public:
    static constexpr const char* pageId = "sticker-tools";
    static constexpr const char* applyTemplateWizardId = "sticker-apply-template";

    struct Services {
        UiModeController* mode = nullptr; // outlives the tabs; may be null (no debug tools)
        std::function<std::filesystem::path()> templatesDir;
    };

    StickerToolsViewModel(DeviceTabViewModel* tab, Services services);

    [[nodiscard]] QVariantList tools() const;
    [[nodiscard]] QString currentTool() const { return m_current; }
    [[nodiscard]] QString currentTitle() const;
    [[nodiscard]] StickerBatchViewModel* batch() const { return m_batch; }
    [[nodiscard]] StickerHistoryViewModel* history() const { return m_history; }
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
    StickerBatchViewModel* m_batch = nullptr;     // child
    StickerHistoryViewModel* m_history = nullptr; // child
    QString m_current;
};

} // namespace hwio::gui
