#include "wizard/sticker_alarm_wizard.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/history.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_config_texts.h"
#include "viewmodels/sticker_config_view_model.h"
#include "wizard/wizard.h"
#include "wizard/wizard_registry.h"

#include <QLatin1String>
#include <QLocale>
#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

namespace formats = sticker::formats;
namespace texts = sticker_config_texts;
using formats::ChannelKind;

const QString sensorControl = QStringLiteral("sticker-alarm-sensor");
const QString valueControl = QStringLiteral("sticker-alarm-value");
const QString conditionControl = QStringLiteral("sticker-alarm-condition");

// A number as typed: '.' or ',' as the decimal separator; nullopt when it is none.
std::optional<float> parseNumber(const QString& text) {
    QString normalized = text.trimmed();
    normalized.replace(QLatin1Char(','), QLatin1Char('.'));
    if (normalized.isEmpty()) {
        return std::nullopt;
    }
    bool ok = false;
    const double value = QLocale::c().toDouble(normalized, &ok);
    if (!ok) {
        return std::nullopt;
    }
    return static_cast<float>(value);
}

// The state triggers a channel offers (Manager AlarmStateMode.offeredFor), as from << 1 | to.
std::vector<int> offeredModes(bool momentary) {
    if (momentary) {
        return {0b01, 0b11, 0b00}; // each event, motion, stillness
    }
    return {0b00, 0b11, 0b01, 0b10}; // active on 0, active on 1, rising, falling
}

} // namespace

StickerAlarmWizard::StickerAlarmWizard(QObject* parent) : Wizard(parent) {}

StickerAlarmWizard::StickerAlarmWizard(QObject* parent,
                                       std::function<StickerConfigViewModel*()> form)
    : Wizard(parent), m_form([form = std::move(form)](DeviceTabViewModel* /*tab*/) {
          return form ? form() : nullptr;
      }),
      m_id(QStringLiteral("sticker-template-alarm")) {}

StickerAlarmWizard::StickerAlarmWizard(
    QObject* parent, QString id,
    std::function<StickerConfigViewModel*(DeviceTabViewModel* tab)> form)
    : Wizard(parent), m_form(std::move(form)), m_id(std::move(id)) {}

QString StickerAlarmWizard::id() const { return m_id; }

QString StickerAlarmWizard::title() const {
    return m_editing ? tr("Edit alarm %1").arg(m_index + 1) : tr("Add alarm");
}

bool StickerAlarmWizard::prepare(const QVariantMap& arguments, DeviceTabViewModel* tab) {
    StickerConfigViewModel* config = nullptr;
    if (m_form) {
        config = m_form(tab);
    } else if (tab != nullptr) {
        config = qobject_cast<StickerConfigViewModel*>(
            tab->pageViewModel(QString::fromLatin1(StickerConfigViewModel::pageId)));
    }
    if (config == nullptr || !config->hasForm()) {
        return false; // a STICKER tab whose configuration was read (or an open template)
    }
    const QString mode = arguments.value(QStringLiteral("mode")).toString();
    if (mode == QLatin1String("add") && arguments.size() == 1) {
        const std::optional<std::uint32_t> free = config->firstFreeAlarm();
        if (!free) {
            return false; // 16 rules
        }
        m_index = *free;
        m_editing = false;
    } else if (mode == QLatin1String("edit") && arguments.size() == 2) {
        bool ok = false;
        const int index = arguments.value(QStringLiteral("index")).toInt(&ok);
        if (!ok || index < 0 || !config->alarm(static_cast<std::uint32_t>(index))) {
            return false; // no such rule
        }
        m_index = static_cast<std::uint32_t>(index);
        m_editing = true;
        m_initial = config->alarm(m_index);
        if (m_form && m_initial && m_initial->slot >= 1 &&
            m_initial->slot <= formats::alarmSlotMax) {
            m_assumed.at(m_initial->slot - 1) = m_initial->sensorType; // the type the rule names
        }
    } else {
        return false;
    }
    m_tab = tab;
    m_config = config;
    return true;
}

void StickerAlarmWizard::start(const ErrorInfo& context, DeviceTabViewModel* tab) {
    (void)context;
    (void)tab; // set by prepare()
    if (m_config.isNull()) {
        emit finished(false);
        return;
    }
    const formats::SlotTypes types = slotTypes();
    const std::vector<std::uint32_t> available = formats::alarmSlots(types);
    if (m_initial) {
        m_enabled = m_initial->enabled;
        if (std::ranges::find(available, m_initial->slot) != available.end()) {
            m_slot = m_initial->slot;
        }
        const bool stale = formats::alarmRuleStale(*m_initial, types);
        if (!stale && m_initial->slot == m_slot) {
            for (const formats::SensorChannelInfo* channel : targets()) {
                if (channel->channel == m_initial->channel) {
                    m_channel = channel->channel;
                }
            }
        }
        m_from = m_initial->fromState;
        m_to = m_initial->toState;
        const formats::SensorChannelInfo* info =
            formats::findSensorChannel(m_initial->sensorType, m_initial->channel);
        const ChannelKind kind = info != nullptr ? info->kind : ChannelKind::None;
        if (kind == ChannelKind::Threshold) {
            m_low = texts::numberText(m_initial->lo);
            m_high = texts::numberText(m_initial->hi);
        } else if (kind == ChannelKind::Rate) {
            m_high = texts::numberText(m_initial->hi);
        }
        m_dwell = texts::numberText(m_initial->dwell);
    }
    if (!m_channel) {
        const auto list = targets();
        if (!list.empty()) {
            m_channel = list.front()->channel;
        }
    }
    coerceMode();
    qCInfo(lcGui) << "Alarm wizard:" << (m_editing ? "edit" : "add") << "rule" << m_index;
    emit changed();
}

formats::SlotTypes StickerAlarmWizard::slotTypes() const {
    if (m_form) {
        return m_assumed; // plan 0043 point 9: the type the user named for a 1-Wire slot
    }
    return !m_config.isNull() ? m_config->slotTypes() : formats::SlotTypes{};
}

int StickerAlarmWizard::sensorSlot() const noexcept {
    if (m_form && m_slot >= 1 && m_slot <= formats::alarmSlotMax) {
        return static_cast<int>(m_slot | (m_assumed.at(m_slot - 1) << 8U));
    }
    return static_cast<int>(m_slot);
}

std::vector<const formats::SensorChannelInfo*> StickerAlarmWizard::targets() const {
    return formats::alarmTargets(m_slot, slotTypes());
}

const formats::SensorChannelInfo* StickerAlarmWizard::channelInfo() const {
    if (!m_channel) {
        return nullptr;
    }
    for (const formats::SensorChannelInfo* channel : targets()) {
        if (channel->channel == *m_channel) {
            return channel;
        }
    }
    return nullptr;
}

void StickerAlarmWizard::coerceMode() {
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr || info->kind != ChannelKind::State) {
        return;
    }
    const std::vector<int> modes = offeredModes(info->momentary);
    if (std::ranges::find(modes, mode()) == modes.end()) {
        m_from = static_cast<std::uint8_t>((modes.front() >> 1) & 1);
        m_to = static_cast<std::uint8_t>(modes.front() & 1);
    }
}

// ---- steps --------------------------------------------------------------------------------------

WizardStep StickerAlarmWizard::stepOf(Step step) const {
    WizardStep out;
    out.kind = StepKind::Embedded;
    switch (step) {
    case Step::Sensor:
        out.id = QStringLiteral("sensor");
        out.title = tr("Sensor");
        out.heading = tr("Which sensor should the alarm watch?");
        out.body = tr("The built-in sensors of the STICKER, or a 1-Wire slot with a sensor type.");
        out.embedded = sensorControl;
        out.primaryText = tr("Next");
        break;
    case Step::Value:
        out.id = QStringLiteral("value");
        out.title = tr("Value");
        out.heading = tr("Which value?");
        out.body = tr("Only the values an alarm can watch are listed.");
        out.embedded = valueControl;
        out.primaryText = tr("Next");
        break;
    case Step::Condition:
        out.id = QStringLiteral("condition");
        out.title = tr("Condition");
        out.heading = tr("When should the alarm fire?");
        out.body = tr("The alarm is added to the configuration. It is written to the STICKER with "
                      "“Save to device”.");
        out.embedded = conditionControl;
        out.primaryText = m_editing ? tr("Apply changes") : tr("Add alarm");
        break;
    }
    return out;
}

std::vector<WizardStep> StickerAlarmWizard::plannedSteps() const {
    return {stepOf(Step::Sensor), stepOf(Step::Value), stepOf(Step::Condition)};
}

WizardStep StickerAlarmWizard::current() const { return stepOf(m_step); }

bool StickerAlarmWizard::canPrimary() const {
    if (m_config.isNull()) {
        return false;
    }
    switch (m_step) {
    case Step::Sensor:
        return true;
    case Step::Value:
        return channelInfo() != nullptr;
    case Step::Condition: {
        const formats::SensorChannelInfo* info = channelInfo();
        if (info == nullptr) {
            return false;
        }
        if (info->kind == ChannelKind::Threshold) {
            const auto low = parseNumber(m_low);
            const auto high = parseNumber(m_high);
            const bool inverted = low && high && *high <= *low; // an inverted band blocks (Manager)
            return !inverted;
        }
        return true;
    }
    }
    return false;
}

void StickerAlarmWizard::primary() {
    if (!canPrimary()) {
        return;
    }
    m_error.clear();
    switch (m_step) {
    case Step::Sensor:
        m_step = Step::Value;
        break;
    case Step::Value:
        m_step = Step::Condition;
        break;
    case Step::Condition:
        finish();
        return;
    }
    emit changed();
}

void StickerAlarmWizard::back() {
    m_error.clear();
    if (m_step == Step::Condition) {
        m_step = Step::Value;
    } else if (m_step == Step::Value) {
        m_step = Step::Sensor;
    }
    emit changed();
}

std::optional<formats::AlarmRule> StickerAlarmWizard::rule(QString* error) const {
    const auto fail = [error](const QString& text) {
        if (error != nullptr) {
            *error = text;
        }
        return std::nullopt;
    };
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr) {
        return fail(tr("This sensor has no value an alarm can watch."));
    }
    const std::optional<float> dwell =
        m_dwell.trimmed().isEmpty() ? std::optional<float>(0.0F) : parseNumber(m_dwell);
    if (!dwell || *dwell < 0.0F || *dwell > formats::alarmDwellMax) {
        return fail(tr("Enter a hold time between 0 and 3600 s."));
    }
    formats::AlarmRule rule{
        .slot = static_cast<std::uint8_t>(m_slot),
        .channel = static_cast<std::uint8_t>(info->channel),
        .sensorType = static_cast<std::uint8_t>(formats::alarmSlotType(m_slot, slotTypes())),
        .enabled = m_enabled,
        .fromState = 0,
        .toState = 1,
        .lo = 0,
        .hi = 0,
        .dwell = *dwell};
    switch (info->kind) {
    case ChannelKind::Threshold: {
        const auto low = parseNumber(m_low);
        const auto high = parseNumber(m_high);
        if (!low || !high) {
            return fail(tr("Enter the lower and upper limit (a number)."));
        }
        if (*high <= *low) {
            return fail(tr("The upper limit must be above the lower one."));
        }
        rule.lo = *low;
        rule.hi = *high;
        break;
    }
    case ChannelKind::State:
        rule.fromState = m_from;
        rule.toState = m_to;
        break;
    case ChannelKind::Rate: {
        const auto count = parseNumber(m_high);
        if (!count) {
            return fail(tr("Enter the count (a number)."));
        }
        rule.hi = *count;
        break;
    }
    case ChannelKind::None:
        return fail(tr("This sensor has no value an alarm can watch."));
    }
    if (!formats::alarmRuleShapeValid(rule, info->kind)) {
        return fail(tr("The STICKER would refuse this alarm. Check the values."));
    }
    if (!m_config.isNull()) {
        for (const formats::AlarmRule& other : m_config->alarmsExcept(m_index)) {
            if (formats::alarmRulesDuplicate(rule, other)) {
                return fail(tr("An identical alarm exists already. Change it or cancel."));
            }
        }
    }
    return rule;
}

void StickerAlarmWizard::finish() {
    QString error;
    const std::optional<formats::AlarmRule> made = rule(&error);
    if (!made) {
        m_error = error;
        emit changed();
        return;
    }
    // ADR-0411: Finish changes the form only; nothing is sent to the STICKER.
    if (m_config.isNull() || !m_config->setAlarm(m_index, *made)) {
        emit finished(false);
        return;
    }
    emit finished(true);
}

// ---- the controls ------------------------------------------------------------------------------

QVariantList StickerAlarmWizard::sensorOptions() const {
    QVariantList options;
    if (m_form) {
        // A template (plan 0043 amendment point 9, "All channels"): the built-in sensors and every
        // 1-Wire sensor type on every slot; the rule names the slot and the type.
        options.append(QVariantMap{
            {QStringLiteral("value"), 0},
            {QStringLiteral("text"), texts::slotText(0, formats::sensorTypeMotherboard)}});
        for (std::uint32_t slot = 1; slot <= formats::alarmSlotMax; ++slot) {
            for (const formats::SensorTypeInfo& type : formats::sensorTypes()) {
                formats::SlotTypes types{};
                types.at(slot - 1) = type.id;
                if (type.id == formats::sensorTypeMotherboard ||
                    formats::alarmTargets(slot, types).empty()) {
                    continue;
                }
                options.append(
                    QVariantMap{{QStringLiteral("value"), static_cast<int>(slot | (type.id << 8U))},
                                {QStringLiteral("text"), texts::slotText(slot, type.id)}});
            }
        }
        return options;
    }
    const formats::SlotTypes types = slotTypes();
    for (const std::uint32_t slot : formats::alarmSlots(types)) {
        options.append(QVariantMap{
            {QStringLiteral("value"), static_cast<int>(slot)},
            {QStringLiteral("text"), texts::slotText(slot, formats::alarmSlotType(slot, types))}});
    }
    return options;
}

QString StickerAlarmWizard::staleText() const {
    if (!m_initial || !formats::alarmRuleStale(*m_initial, slotTypes())) {
        return {};
    }
    return tr("This alarm was set up for %1. Choose the value again for the sensor the slot "
              "expects now.")
        .arg(texts::sensorTypeText(m_initial->sensorType));
}

QVariantList StickerAlarmWizard::channelOptions() const {
    QVariantList options;
    const formats::SensorTypeInfo* type = formats::alarmSlotSensorType(m_slot, slotTypes());
    if (type == nullptr) {
        return options;
    }
    for (const formats::SensorChannelInfo* channel : targets()) {
        options.append(QVariantMap{{QStringLiteral("value"), static_cast<int>(channel->channel)},
                                   {QStringLiteral("text"), texts::channelText(*type, *channel)}});
    }
    return options;
}

QString StickerAlarmWizard::kindText() const {
    const formats::SensorChannelInfo* info = channelInfo();
    return info != nullptr ? tr("Alarm type: %1").arg(texts::kindText(info->kind)) : QString();
}

QString StickerAlarmWizard::kind() const {
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr) {
        return {};
    }
    switch (info->kind) {
    case ChannelKind::Threshold:
        return QStringLiteral("threshold");
    case ChannelKind::State:
        return QStringLiteral("state");
    case ChannelKind::Rate:
        return QStringLiteral("rate");
    case ChannelKind::None:
        break;
    }
    return {};
}

QString StickerAlarmWizard::unit() const {
    const formats::SensorChannelInfo* info = channelInfo();
    return info != nullptr ? texts::unitText(info->unit) : QString();
}

QVariantList StickerAlarmWizard::modeOptions() const {
    QVariantList options;
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr || info->kind != ChannelKind::State) {
        return options;
    }
    for (const int value : offeredModes(info->momentary)) {
        options.append(QVariantMap{
            {QStringLiteral("value"), value},
            {QStringLiteral("text"),
             texts::stateModeText(static_cast<std::uint8_t>((value >> 1) & 1),
                                  static_cast<std::uint8_t>(value & 1), info->momentary)}});
    }
    return options;
}

QString StickerAlarmWizard::conditionHint() const {
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr) {
        return {};
    }
    switch (info->kind) {
    case ChannelKind::Threshold: {
        const auto low = parseNumber(m_low);
        const auto high = parseNumber(m_high);
        return low && high && *high <= *low
                   ? tr("The upper limit must be above the lower limit.")
                   : tr("The alarm fires when the value leaves the band between the limits.");
    }
    case ChannelKind::Rate:
        return tr("The alarm fires when the count grows by at least this value within the "
                  "window.");
    case ChannelKind::State:
    case ChannelKind::None:
        break;
    }
    return {};
}

QString StickerAlarmWizard::dwellLabel() const {
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr) {
        return {};
    }
    switch (info->kind) {
    case ChannelKind::Threshold:
        return tr("Delay before the alarm");
    case ChannelKind::Rate:
        return tr("Counting window");
    case ChannelKind::State:
        if (!info->momentary) {
            return tr("Confirm time");
        }
        return mode() == 0b01 ? tr("Re-arm hold") : tr("Quiet time");
    case ChannelKind::None:
        break;
    }
    return {};
}

QString StickerAlarmWizard::dwellHint() const {
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr) {
        return {};
    }
    switch (info->kind) {
    case ChannelKind::Threshold:
        return tr("The value must stay outside the band this long before the alarm fires (0 = at "
                  "once).");
    case ChannelKind::Rate:
        return tr("0 = one report interval.");
    case ChannelKind::State:
        if (!info->momentary) {
            return tr("The input must hold the triggering state this long before the alarm fires; "
                      "it then stays active as long before it can fire again (0 = at once).");
        }
        if (mode() == 0b11) {
            return tr("The alarm fires on the first event and ends when no event came for this "
                      "long.");
        }
        if (mode() == 0b00) {
            return tr("The alarm fires when no event came for this long; the next event ends it.");
        }
        return tr("After it fired, the alarm waits this long before it can fire again.");
    case ChannelKind::None:
        break;
    }
    return {};
}

void StickerAlarmWizard::setSensorSlot(int slot) {
    if (slot < 0) {
        return;
    }
    // The same value on the new slot when it has one (two probes of one type), else its first.
    const formats::SensorChannelInfo* previous = channelInfo();
    if (m_form) {
        // A template: slot | type << 8 (sensorOptions).
        const auto value = static_cast<std::uint32_t>(slot);
        const std::uint32_t number = value & 0xFFU;
        const std::uint32_t type = value >> 8U;
        if (number > formats::alarmSlotMax || (number == 0 && type != 0) ||
            (number >= 1 && formats::alarmTargets(number,
                                                  [&] {
                                                      formats::SlotTypes types{};
                                                      types.at(number - 1) = type;
                                                      return types;
                                                  }())
                                .empty())) {
            return;
        }
        if (number == m_slot && (number == 0 || m_assumed.at(number - 1) == type)) {
            return;
        }
        if (number >= 1) {
            m_assumed.at(number - 1) = type;
        }
    } else {
        if (std::cmp_equal(slot, m_slot)) {
            return;
        }
        const std::vector<std::uint32_t> available = formats::alarmSlots(slotTypes());
        if (std::ranges::find(available, static_cast<std::uint32_t>(slot)) == available.end()) {
            return;
        }
    }
    m_slot = static_cast<std::uint32_t>(slot) & 0xFFU;
    m_channel.reset();
    const auto list = targets();
    for (const formats::SensorChannelInfo* channel : list) {
        if (previous != nullptr && channel->name == previous->name) {
            m_channel = channel->channel;
        }
    }
    if (!m_channel && !list.empty()) {
        m_channel = list.front()->channel;
    }
    coerceMode();
    m_error.clear();
    emit changed();
}

void StickerAlarmWizard::setChannel(int channel) {
    if (channel < 0 || (m_channel && std::cmp_equal(*m_channel, channel))) {
        return;
    }
    for (const formats::SensorChannelInfo* info : targets()) {
        if (std::cmp_equal(info->channel, channel)) {
            m_channel = info->channel;
            coerceMode();
            m_error.clear();
            emit changed();
            return;
        }
    }
}

void StickerAlarmWizard::setMode(int mode) {
    const formats::SensorChannelInfo* info = channelInfo();
    if (info == nullptr || info->kind != ChannelKind::State) {
        return;
    }
    const std::vector<int> modes = offeredModes(info->momentary);
    if (std::ranges::find(modes, mode) == modes.end()) {
        return;
    }
    m_from = static_cast<std::uint8_t>((mode >> 1) & 1);
    m_to = static_cast<std::uint8_t>(mode & 1);
    emit changed();
}

void StickerAlarmWizard::setLowText(const QString& text) {
    if (text != m_low) {
        m_low = text;
        m_error.clear();
        emit changed();
    }
}

void StickerAlarmWizard::setHighText(const QString& text) {
    if (text != m_high) {
        m_high = text;
        m_error.clear();
        emit changed();
    }
}

void StickerAlarmWizard::setDwellText(const QString& text) {
    if (text != m_dwell) {
        m_dwell = text;
        m_error.clear();
        emit changed();
    }
}

// ---- registration -------------------------------------------------------------------------------

void registerStickerAlarmWizard(AppViewModel& app) {
    (void)app.wizardRegistry().add(WizardDescriptor{
        .id = WizardId::StickerAlarm,
        .perTab = true,
        .localDeviceOnly = false,
        // Qt parent ownership: the WizardViewModel.
        .create = [](QObject* parent) -> Wizard* {
            return new StickerAlarmWizard(parent); // NOLINT(cppcoreguidelines-owning-memory)
        }});
    const auto qml = [](const char* file) {
        return QUrl(QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/sticker/config/") +
                    QString::fromLatin1(file));
    };
    (void)app.wizardRegistry().addEmbedded(sensorControl, qml("AlarmSensorStep.qml"));
    (void)app.wizardRegistry().addEmbedded(valueControl, qml("AlarmValueStep.qml"));
    (void)app.wizardRegistry().addEmbedded(conditionControl, qml("AlarmConditionStep.qml"));
}

void registerStickerBatchAlarmWizard(
    AppViewModel& app, std::function<StickerConfigViewModel*(DeviceTabViewModel* tab)> form) {
    (void)app.wizardRegistry().add(WizardDescriptor{
        .id = WizardId::StickerBatchAlarm,
        .perTab = true,
        .localDeviceOnly = false,
        // Qt parent ownership: the WizardViewModel.
        .create = [form = std::move(form)](QObject* parent) -> Wizard* {
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            return new StickerAlarmWizard(parent, QStringLiteral("sticker-batch-alarm"), form);
        }});
}

void registerStickerTemplateAlarmWizard(AppViewModel& app,
                                        std::function<StickerConfigViewModel*()> form) {
    (void)app.wizardRegistry().add(WizardDescriptor{
        .id = WizardId::StickerTemplateAlarm,
        .perTab = false, // ADR-0457 point 5: the global wizard instance
        .localDeviceOnly = false,
        // Qt parent ownership: the WizardViewModel.
        .create = [form = std::move(form)](QObject* parent) -> Wizard* {
            return new StickerAlarmWizard(parent, form); // NOLINT(cppcoreguidelines-owning-memory)
        }});
}

} // namespace hwio::gui
