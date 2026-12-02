#pragma once

// StickerApplyTemplateWizard - "Apply template", a wizard view of the STICKER tab
// (plan/features/0043-sticker-nfc-gui-tools.md step 2, amendment 2026-12-01 point 2; ADR-0457
// point 2; WizardId::StickerApplyTemplate "sticker-apply-template"; `hwio sticker template apply
// --save` is the behavioural reference).
//
// Steps: 1 Choose (a Choice step: the templates of the folder, ≤ TemplateStore::maxTemplates),
// 2 Read (the STICKER's configuration), 3 Review (the differences, sticker_template_apply.h, and
// what the migration of an older template changed), 4 Write (set_param with save: the STICKER
// restarts), 5 Result. Read and Write show progress; the tab is busy meanwhile (closing it asks).
// Cancel while reading drops the result; Cancel while writing asks first and then stops the
// session without blocking (StickerTabViewModel::cancelOperations: the STICKER may keep a part of
// the template; "Read again" on the Info page). The embedded control "sticker-apply-template"
// (qml/sticker/tools/ApplyTemplateStep.qml) shows the progress, the differences and the result.
//
// Ownership: created by the WizardRegistry factory with the WizardViewModel as Qt parent; keeps
// the tab as QPointer (wizard contract). GUI thread only.

#include "hwio/core/result.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/error_info.h"
#include "wizard/wizard.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

namespace hwio::gui {

class AppViewModel;
class DeviceTabViewModel;

class StickerApplyTemplateWizard : public Wizard {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by the wizard registry")

    Q_PROPERTY(QString templateName READ templateName NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    // [{setting, device, value, changed}], changed rows first.
    Q_PROPERTY(QVariantList differences READ differences NOTIFY changed)
    Q_PROPERTY(int changedCount READ changedCount NOTIFY changed)
    // What the migration of an older template changed (ADR-0350: shown before writing).
    Q_PROPERTY(QStringList notes READ notes NOTIFY changed)
    Q_PROPERTY(QString resultText READ resultText NOTIFY changed)
    Q_PROPERTY(bool succeeded READ succeeded NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    enum class Step : std::uint8_t { Choose, Read, Review, Write, Result };

    StickerApplyTemplateWizard(QObject* parent, std::function<std::filesystem::path()> folder);

    [[nodiscard]] QString id() const override { return QStringLiteral("sticker-apply-template"); }
    [[nodiscard]] QString title() const override;
    // {} or {"template": NAME} (preselected) on a STICKER tab; anything else is refused.
    [[nodiscard]] bool prepare(const QVariantMap& arguments, DeviceTabViewModel* tab) override;
    void start(const ErrorInfo& context, DeviceTabViewModel* tab) override;
    [[nodiscard]] std::vector<WizardStep> plannedSteps() const override;
    [[nodiscard]] WizardStep current() const override;
    void primary() override;
    void back() override;
    void choose(const QString& choiceId) override;
    [[nodiscard]] bool canBack() const override;
    [[nodiscard]] bool canPrimary() const override;
    [[nodiscard]] QString busyCancelText() const override;
    void cancelOperation() override;
    void aboutToClose() override;
    [[nodiscard]] QObject* embeddedViewModel() override { return this; }

    [[nodiscard]] Step step() const noexcept { return m_step; }
    [[nodiscard]] QString templateName() const;
    [[nodiscard]] bool busy() const noexcept { return m_busy; }
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] QVariantList differences() const { return m_differences; }
    [[nodiscard]] int changedCount() const noexcept { return m_changed; }
    [[nodiscard]] QStringList notes() const;
    [[nodiscard]] QString resultText() const { return m_result; }
    [[nodiscard]] bool succeeded() const noexcept { return m_succeeded; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }

private:
    void loadTemplates();
    void read();
    void onRead(std::uint64_t run, Result<sticker::proto::ConfigValues> config);
    void write();
    void onWritten(std::uint64_t run, Result<sticker::SetParamResult> result);
    void setBusy(bool busy, const QString& text);
    [[nodiscard]] static WizardStep stepOf(Step step);

    std::function<std::filesystem::path()> m_folder;
    QPointer<DeviceTabViewModel> m_tab;
    Step m_step = Step::Choose;
    std::vector<sticker::formats::ConfigTemplate> m_templates; // ≤ TemplateStore::maxTemplates
    QString m_chosen;
    std::optional<sticker::formats::ConfigTemplate> m_template;
    std::optional<sticker::proto::ConfigValues> m_device;
    QVariantList m_differences; // ≤ sticker_template_apply::maxDifferences
    int m_changed = 0;
    std::uint64_t m_run = 0; // the operation a result belongs to (a cancelled one is dropped)
    bool m_busy = false;
    bool m_tabBusy = false;
    bool m_succeeded = false;
    QString m_result;
    ErrorInfo m_error;
};

void registerStickerApplyTemplateWizard(AppViewModel& app,
                                        std::function<std::filesystem::path()> folder);

} // namespace hwio::gui
