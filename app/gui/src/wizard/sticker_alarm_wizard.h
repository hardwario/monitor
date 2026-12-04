#pragma once

// StickerAlarmWizard - adds or edits one alarm rule of the STICKER Configuration page
// (plan/features/0042-sticker-nfc-gui-core.md step 5; ADR-0411, ADR-0456; WizardId::StickerAlarm
// "sticker-alarm"). A wizard view of the STICKER tab (ADR-0386), opened with
// WizardLauncher::start("sticker-alarm", tab, {"mode": "add"} | {"mode": "edit", "index": N}).
//
// Steps follow the Manager's alarm wizard (alarm_wizard.dart, one form there): 1 Sensor (the
// built-in sensors or a typed 1-Wire slot), 2 Value (a channel of that slot an alarm can watch),
// 3 Condition (threshold band, state trigger or count, and the hold time); each is an Embedded
// step with a named control in qml/sticker/config/. Validation as the Manager and the firmware
// (alarm_rules.h): limits entered, upper above lower, hold time 0..3600 s, the firmware's shape
// checks, no identical rule. Finish writes the rule into the Configuration form only
// (StickerConfigViewModel::setAlarm; nothing is sent); Cancel changes nothing. While the STICKER is
// away the wizard stays and Finish still changes the form (ADR-0456).
//
// Plan 0043 (ADR-0457 point 5): the same wizard edits a template's alarm on the global STICKER
// templates page: "sticker-template-alarm", a global wizard (the global wizard instance, ADR-0386)
// whose form is the templates page's editor (`form`), not a tab's Configuration page.
//
// Plan 0068 (ADR-0465): "sticker-batch-alarm", a wizard view of the STICKER tab, edits an alarm of
// the Batch tool's blank form (the tab's StickerBatchViewModel::form()); like the template
// variant it offers every sensor type on a 1-Wire slot (the STICKERs are not known).
//
// Ownership: created by the WizardRegistry factory with the WizardViewModel as Qt parent; keeps
// the tab and the page view model as QPointer (wizard contract). GUI thread only.

#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/history.h"
#include "viewmodels/error_info.h"
#include "wizard/wizard.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace hwio::gui {

class AppViewModel;
class DeviceTabViewModel;
class StickerConfigViewModel;

class StickerAlarmWizard : public Wizard {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by the wizard registry")

    // Sensor step: [{value, text}] and the chosen slot.
    Q_PROPERTY(QVariantList sensorOptions READ sensorOptions NOTIFY changed)
    Q_PROPERTY(int sensorSlot READ sensorSlot NOTIFY changed)
    // The edited rule was written for another sensor type than its slot expects now.
    Q_PROPERTY(QString staleText READ staleText NOTIFY changed)
    // Value step.
    Q_PROPERTY(QVariantList channels READ channelOptions NOTIFY changed)
    Q_PROPERTY(int channel READ channel NOTIFY changed) // -1 = none
    Q_PROPERTY(QString kindText READ kindText NOTIFY changed)
    // Condition step: kind "threshold" | "state" | "rate" | "".
    Q_PROPERTY(QString kind READ kind NOTIFY changed)
    Q_PROPERTY(QString unit READ unit NOTIFY changed)
    Q_PROPERTY(QVariantList modes READ modeOptions NOTIFY changed) // state: [{value, text}]
    Q_PROPERTY(int mode READ mode NOTIFY changed)                  // from << 1 | to
    Q_PROPERTY(QString lowText READ lowText NOTIFY changed)
    Q_PROPERTY(QString highText READ highText NOTIFY changed)
    Q_PROPERTY(QString dwellText READ dwellText NOTIFY changed)
    Q_PROPERTY(QString conditionHint READ conditionHint NOTIFY changed)
    Q_PROPERTY(QString dwellLabel READ dwellLabel NOTIFY changed)
    Q_PROPERTY(QString dwellHint READ dwellHint NOTIFY changed)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed) // "" = none

public:
    enum class Step : std::uint8_t { Sensor, Value, Condition };

    explicit StickerAlarmWizard(QObject* parent);
    // Plan 0043: the template variant ("sticker-template-alarm") on `form()`.
    StickerAlarmWizard(QObject* parent, std::function<StickerConfigViewModel*()> form);
    // Plan 0068: a form without a STICKER (`id` "sticker-batch-alarm") found from the tab.
    StickerAlarmWizard(QObject* parent, QString id,
                       std::function<StickerConfigViewModel*(DeviceTabViewModel* tab)> form);

    [[nodiscard]] QString id() const override;
    [[nodiscard]] QString title() const override;
    // {"mode": "add"} (a free rule) or {"mode": "edit", "index": N} (an occupied rule N) of the
    // tab's Configuration form; anything else is refused.
    [[nodiscard]] bool prepare(const QVariantMap& arguments, DeviceTabViewModel* tab) override;
    void start(const ErrorInfo& context, DeviceTabViewModel* tab) override;
    [[nodiscard]] std::vector<WizardStep> plannedSteps() const override;
    [[nodiscard]] WizardStep current() const override;
    void primary() override;
    void back() override;
    [[nodiscard]] bool canBack() const override { return m_step != Step::Sensor; }
    [[nodiscard]] bool canPrimary() const override;
    [[nodiscard]] QObject* embeddedViewModel() override { return this; }

    [[nodiscard]] Step step() const noexcept { return m_step; }
    [[nodiscard]] std::uint32_t ruleIndex() const noexcept { return m_index; }
    [[nodiscard]] bool editing() const noexcept { return m_editing; }

    [[nodiscard]] QVariantList sensorOptions() const;
    // The chosen sensor option: the slot; in the template variant a 1-Wire slot as
    // slot | type << 8 (a template carries no slot types: the user names the type, plan 0043
    // amendment point 9).
    [[nodiscard]] int sensorSlot() const noexcept;
    [[nodiscard]] QString staleText() const;
    [[nodiscard]] QVariantList channelOptions() const;
    [[nodiscard]] int channel() const { return m_channel ? static_cast<int>(*m_channel) : -1; }
    [[nodiscard]] QString kindText() const;
    [[nodiscard]] QString kind() const;
    [[nodiscard]] QString unit() const;
    [[nodiscard]] QVariantList modeOptions() const;
    [[nodiscard]] int mode() const noexcept { return (m_from << 1) | m_to; }
    [[nodiscard]] QString lowText() const { return m_low; }
    [[nodiscard]] QString highText() const { return m_high; }
    [[nodiscard]] QString dwellText() const { return m_dwell; }
    [[nodiscard]] QString conditionHint() const;
    [[nodiscard]] QString dwellLabel() const;
    [[nodiscard]] QString dwellHint() const;
    [[nodiscard]] QString errorText() const { return m_error; }

    Q_INVOKABLE void setSensorSlot(int slot);
    Q_INVOKABLE void setChannel(int channel);
    Q_INVOKABLE void setMode(int mode);
    Q_INVOKABLE void setLowText(const QString& text);
    Q_INVOKABLE void setHighText(const QString& text);
    Q_INVOKABLE void setDwellText(const QString& text);

    // The rule the condition step describes now, or the reason it cannot be one (tests).
    [[nodiscard]] std::optional<sticker::formats::AlarmRule> rule(QString* error = nullptr) const;

private:
    [[nodiscard]] const sticker::formats::SensorChannelInfo* channelInfo() const;
    [[nodiscard]] std::vector<const sticker::formats::SensorChannelInfo*> targets() const;
    [[nodiscard]] sticker::formats::SlotTypes slotTypes() const;
    [[nodiscard]] WizardStep stepOf(Step step) const;
    void coerceMode();
    void finish();

    // The variants without a STICKER (template, batch form): the form of the tab (or global).
    std::function<StickerConfigViewModel*(DeviceTabViewModel* tab)> m_form;
    QString m_id = QStringLiteral("sticker-alarm");
    sticker::formats::SlotTypes m_assumed{}; // the template variant: the named types
    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerConfigViewModel> m_config;
    Step m_step = Step::Sensor;
    std::uint32_t m_index = 0;
    bool m_editing = false;
    std::optional<sticker::formats::AlarmRule> m_initial;
    std::uint32_t m_slot = sticker::formats::alarmSlotMotherboard;
    std::optional<std::uint32_t> m_channel;
    bool m_enabled = true;
    std::uint8_t m_from = 0;
    std::uint8_t m_to = 1;
    QString m_low;
    QString m_high;
    QString m_dwell = QStringLiteral("0");
    QString m_error;
};

void registerStickerAlarmWizard(AppViewModel& app);
// Plan 0043: "sticker-template-alarm" on the form `form()` returns (the templates page's editor).
void registerStickerTemplateAlarmWizard(AppViewModel& app,
                                        std::function<StickerConfigViewModel*()> form);
// Plan 0068: "sticker-batch-alarm" (per tab) on the form `form(tab)` returns (the Batch tool's).
void registerStickerBatchAlarmWizard(
    AppViewModel& app, std::function<StickerConfigViewModel*(DeviceTabViewModel* tab)> form);

} // namespace hwio::gui
