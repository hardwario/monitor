#include "viewmodels/sticker_config_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/device/sticker_batch_change.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/config_file.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker/sticker_files.h"
#include "viewmodels/sticker_config_texts.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "wizard/wizard_view_model.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QLatin1String>
#include <QLoggingCategory>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>
#include <QtCore/qttranslation.h>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::gui {

namespace {

using sticker::Setting;
using sticker::SettingType;
using sticker::proto::ConfigGroup;
using sticker::proto::FieldValue;
namespace formats = sticker::formats;
namespace texts = sticker_config_texts;
namespace files = sticker_files;

// The rows of each section, in page order (Manager config_sections.dart: radio mode first, then
// the network, the join identity, the data rate and the link check).
constexpr std::array<std::string_view, 10> lorawanRows{"radio_mode",
                                                       "lrw_region",
                                                       "lrw_sub_band",
                                                       "lrw_network",
                                                       "radio_deveui",
                                                       "lrw_activation",
                                                       "lrw_adr",
                                                       "lrw_datarate",
                                                       "radio_link_check_interval",
                                                       "radio_link_check_fail_rejoin"};
constexpr std::array<std::string_view, 5> measurementRows{
    "interval_sample", "interval_report", "interval_announce", "battery_level", "calibration"};
constexpr std::array<std::string_view, 23> sensorRows{"cap_sht",
                                                      "cap_barometer",
                                                      "cap_light_sensor",
                                                      "cap_hall_left",
                                                      "hall_left_counter",
                                                      "cap_hall_right",
                                                      "hall_right_counter",
                                                      "cap_accelerometer",
                                                      "accel_motion_sensitivity",
                                                      "cap_gpio_mode",
                                                      "cap_gpio_input_a",
                                                      "input_a_counter",
                                                      "cap_gpio_input_b",
                                                      "input_b_counter",
                                                      "cap_w1_sensors",
                                                      "sensor1_type",
                                                      "sensor1_rom",
                                                      "sensor2_type",
                                                      "sensor2_rom",
                                                      "sensor3_type",
                                                      "sensor3_rom",
                                                      "sensor4_type",
                                                      "sensor4_rom"};
constexpr std::array<std::string_view, 1> historyRows{"history_enable"};
constexpr std::array<std::string_view, 3> alarmRows{"alarm_limit", "alarm_buzzer_mode",
                                                    "radio_alarm_ack"};
constexpr std::array<std::string_view, 6> keyRows{"lrw_joineui",  "lrw_devaddr", "lrw_nwkkey",
                                                  "radio_appkey", "lrw_nwkskey", "lrw_appskey"};

// Not NFC-writable (vendor channel / not over NFC): not in the form.
constexpr std::array<std::string_view, 5> excludedRows{"vendor_reset_allow", "p2p_frequency",
                                                       "p2p_spreading_factor", "p2p_tx_power",
                                                       "p2p_modulation"};

constexpr std::string_view historyChannelsName = "history_channels";
constexpr std::string_view historyEnableName = "history_enable";
constexpr std::string_view intervalReportName = "interval_report";

constexpr const char* mask = "••••••••••••••••";

template <std::size_t N>
bool contains(const std::array<std::string_view, N>& rows, std::string_view name) {
    return std::ranges::find(rows, name) != rows.end();
}

// Plan 0043: a field a configuration template carries (formats::templateSectionFields).
bool templateField(const Setting& setting) {
    if (!setting.group) {
        return false;
    }
    const auto group = *setting.group;
    return std::ranges::any_of(
        formats::allTemplateSections(), [group, &setting](const formats::TemplateSection section) {
            if (formats::templateSectionGroup(section) != group) {
                return false;
            }
            const std::span<const std::uint32_t> fields = formats::templateSectionFields(section);
            return std::ranges::find(fields, setting.field) != fields.end();
        });
}

// The rows of a form: every one (a device), a template's fields, or (plan 0068) the settings a
// batch may change.
enum class RowFilter : std::uint8_t { All, Template, Batch };

template <std::size_t N>
std::vector<const Setting*> settingsOf(const std::array<std::string_view, N>& rows,
                                       RowFilter filter) {
    std::vector<const Setting*> out;
    for (const std::string_view name : rows) {
        const Setting* setting = sticker::findSetting(name);
        if (setting == nullptr || (filter == RowFilter::Template && !templateField(*setting)) ||
            (filter == RowFilter::Batch && !device::batchSelectable(*setting))) {
            continue;
        }
        out.push_back(setting);
    }
    return out;
}

bool isSensorType(const Setting& setting) {
    return setting.group == ConfigGroup::Sensors && setting.name.starts_with("sensor") &&
           setting.name.ends_with("_type");
}

QString editorOf(const Setting& setting) {
    if (isSensorType(setting)) {
        return QStringLiteral("sensorType");
    }
    switch (setting.type) {
    case SettingType::Bool:
        return QStringLiteral("bool");
    case SettingType::Enum:
        return QStringLiteral("enum");
    case SettingType::Uint:
        return QStringLiteral("number");
    case SettingType::Bytes:
        return QStringLiteral("hex");
    }
    return QStringLiteral("number");
}

std::string keyOf(const Setting& setting) { return sticker::settingKey(setting); }

QString utf8(const std::string& text) { return QString::fromStdString(text); }

std::uint32_t uintOf(const FieldValue* value) {
    if (value != nullptr) {
        if (const auto* number = std::get_if<std::uint32_t>(value)) {
            return *number;
        }
    }
    return 0;
}

const Setting* alarmSetting(std::uint32_t index) {
    return sticker::findSetting(ConfigGroup::Alarms, formats::alarmRuleField(index));
}

QVariantMap optionOf(std::uint32_t value, const QString& text) {
    return QVariantMap{{QStringLiteral("value"), static_cast<int>(value)},
                       {QStringLiteral("text"), text}};
}

// The options of a sensor-type editor: none, every type but the motherboard, and the current
// value when it is not a known type.
QVariantList sensorTypeOptions(const FieldValue* value) {
    QVariantList options;
    const std::uint32_t current = uintOf(value);
    bool known = current == formats::sensorTypeNone;
    options.append(QVariantMap{{QStringLiteral("value"), 0},
                               {QStringLiteral("text"), texts::sensorTypeText(0)}});
    for (const formats::SensorTypeInfo& type : formats::sensorTypes()) {
        if (type.id == formats::sensorTypeMotherboard) {
            continue;
        }
        known = known || type.id == current;
        options.append(optionOf(type.id, texts::sensorTypeText(type.id)));
    }
    if (!known) {
        options.append(optionOf(current, texts::sensorTypeText(current)));
    }
    return options;
}

// OptionsRole of a row: the sensor types or the values of an enum.
QVariantList optionsOf(const Setting& setting, const FieldValue* value) {
    if (isSensorType(setting)) {
        return sensorTypeOptions(value);
    }
    QVariantList options;
    for (const sticker::EnumValue& option : setting.enumValues) {
        options.append(optionOf(option.value, texts::enumValueText(option)));
    }
    return options;
}

// The history entries (slot << 5 | channel) of the form's value, unused entries left out.
std::vector<std::uint32_t> historyEntries(const std::optional<sticker::proto::Bytes>& value) {
    std::vector<std::uint32_t> selected;
    if (!value) {
        return selected;
    }
    for (const std::byte b : *value) {
        if (const auto entry = std::to_integer<std::uint32_t>(b);
            entry != formats::historyUnusedEntry) {
            selected.push_back(entry);
        }
    }
    return selected;
}

QVariantMap historyRow(std::uint32_t entry, const QString& text,
                       const std::vector<std::uint32_t>& selected, bool full) {
    const bool checked = std::ranges::find(selected, entry) != selected.end();
    return QVariantMap{{QStringLiteral("entry"), static_cast<int>(entry)},
                       {QStringLiteral("text"), text},
                       {QStringLiteral("checked"), checked},
                       {QStringLiteral("enabled"), checked || !full}};
}

// Plan 0043 amendment point 9 ("All channels"): a template is written for STICKERs it has never
// seen, so every channel of every 1-Wire sensor type is offered on each slot (an entry names the
// slot and the channel; types sharing a channel number share it).
QVariantList templateHistoryRows(const std::vector<std::uint32_t>& selected, bool full) {
    QVariantList rows;
    std::vector<std::uint32_t> offered;
    for (std::uint32_t slot = 0; slot <= formats::alarmSlotMax; ++slot) {
        for (const formats::SensorTypeInfo& type : formats::sensorTypes()) {
            if ((slot == 0) != (type.id == formats::sensorTypeMotherboard)) {
                continue;
            }
            for (const formats::SensorChannelInfo& channel : type.channels) {
                const std::uint32_t entry = (slot << 5U) | channel.channel;
                if (std::ranges::find(offered, entry) != offered.end()) {
                    continue;
                }
                offered.push_back(entry);
                const QString text = slot == 0 ? texts::channelText(type, channel)
                                               : QStringLiteral("s%1 · %2 · %3")
                                                     .arg(slot)
                                                     .arg(texts::sensorTypeText(type.id))
                                                     .arg(texts::channelText(type, channel));
                rows.append(historyRow(entry, text, selected, full));
            }
        }
    }
    return rows;
}

// The channels of the sensors in the slots of the form.
QVariantList deviceHistoryRows(const formats::SlotTypes& types,
                               const std::vector<std::uint32_t>& selected, bool full) {
    QVariantList rows;
    for (std::uint32_t slot = 0; slot <= formats::alarmSlotMax; ++slot) {
        const formats::SensorTypeInfo* type = formats::alarmSlotSensorType(slot, types);
        if (type == nullptr) {
            continue;
        }
        for (const formats::SensorChannelInfo& channel : type->channels) {
            const std::uint32_t entry = (slot << 5U) | channel.channel;
            const QString text =
                slot == 0
                    ? texts::channelText(*type, channel)
                    : QStringLiteral("s%1 · %2").arg(slot).arg(texts::channelText(*type, channel));
            rows.append(historyRow(entry, text, selected, full));
        }
    }
    return rows;
}

} // namespace

// ---- StickerConfigSectionModel ------------------------------------------------------------------

StickerConfigSectionModel::StickerConfigSectionModel(StickerConfigViewModel& owner,
                                                     StickerConfigSection section,
                                                     std::vector<const Setting*> rows)
    : QAbstractListModel(&owner), m_owner(owner), m_section(section), m_rows(std::move(rows)) {}

int StickerConfigSectionModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant StickerConfigSectionModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    return m_owner.rowData(*m_rows.at(static_cast<std::size_t>(index.row())), role);
}

QHash<int, QByteArray> StickerConfigSectionModel::roleNames() const {
    return {{KeyRole, "key"},           {LabelRole, "label"},         {EditorRole, "editor"},
            {ValueRole, "value"},       {ReadValueRole, "readValue"}, {ChangedRole, "changed"},
            {ValidRole, "valid"},       {ErrorRole, "error"},         {OptionsRole, "options"},
            {UnitRole, "unit"},         {HintRole, "hint"},           {SecretRole, "secret"},
            {RevealedRole, "revealed"}, {SelectedRole, "selected"}};
}

QString StickerConfigSectionModel::title() const {
    switch (m_section) {
    case StickerConfigSection::Lorawan:
        return StickerConfigViewModel::tr("LoRaWAN");
    case StickerConfigSection::Measurement:
        return StickerConfigViewModel::tr("Measurement & reporting");
    case StickerConfigSection::Sensors:
        return StickerConfigViewModel::tr("Sensors");
    case StickerConfigSection::History:
        return StickerConfigViewModel::tr("History");
    case StickerConfigSection::Alarms:
        return StickerConfigViewModel::tr("Alarms");
    case StickerConfigSection::Keys:
        return StickerConfigViewModel::tr("Keys");
    case StickerConfigSection::None:
        break;
    }
    return {};
}

int StickerConfigSectionModel::rowOf(const QString& key) const {
    const std::string wanted = key.toStdString();
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        if (keyOf(*m_rows.at(i)) == wanted || m_rows.at(i)->name == wanted) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void StickerConfigSectionModel::setValue(int row, const QVariant& value) {
    if (row >= 0 && row < count()) {
        m_owner.setRowValue(*m_rows.at(static_cast<std::size_t>(row)), value);
    }
}

void StickerConfigSectionModel::reveal(int row, bool shown) {
    if (row >= 0 && row < count()) {
        m_owner.setRevealed(*m_rows.at(static_cast<std::size_t>(row)), shown);
    }
}

void StickerConfigSectionModel::setSelected(int row, bool selected) {
    if (row >= 0 && row < count()) {
        m_owner.setRowSelected(*m_rows.at(static_cast<std::size_t>(row)), selected);
    }
}

void StickerConfigSectionModel::refresh() {
    if (!m_rows.empty()) {
        emit dataChanged(index(0), index(count() - 1));
    }
}

void StickerConfigSectionModel::retranslate() {
    emit titleChanged();
    refresh();
}

// ---- StickerAlarmListModel ----------------------------------------------------------------------

StickerAlarmListModel::StickerAlarmListModel(StickerConfigViewModel& owner)
    : QAbstractListModel(&owner), m_owner(owner) {}

int StickerAlarmListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> StickerAlarmListModel::roleNames() const {
    return {{IndexRole, "index"},         {TitleRole, "title"},     {TargetRole, "target"},
            {ConditionRole, "condition"}, {EnabledRole, "enabled"}, {ChangedRole, "changed"},
            {DeletedRole, "deleted"},     {StaleRole, "stale"}};
}

QVariant StickerAlarmListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const std::uint32_t rule = m_indexes.at(static_cast<std::size_t>(index.row()));
    const std::optional<formats::AlarmRule> current = m_owner.alarm(rule);
    const std::optional<formats::AlarmRule> shown = current ? current : m_owner.readAlarm(rule);
    switch (role) {
    case IndexRole:
        return static_cast<int>(rule);
    case TitleRole:
        return StickerConfigViewModel::tr("Alarm %1").arg(rule + 1);
    case TargetRole:
        return shown ? texts::alarmTargetText(*shown) : QString();
    case ConditionRole:
        return shown ? texts::alarmConditionText(*shown) : QString();
    case EnabledRole:
        return shown && shown->enabled;
    case ChangedRole:
        return m_owner.alarmChanged(rule);
    case DeletedRole:
        return !current.has_value();
    case StaleRole:
        return shown && formats::alarmRuleStale(*shown, m_owner.slotTypes());
    default:
        return {};
    }
}

void StickerAlarmListModel::rebuild() {
    std::vector<std::uint32_t> indexes;
    for (std::uint32_t i = 0; i < formats::alarmRuleCount; ++i) {
        if (m_owner.alarm(i) || m_owner.readAlarm(i)) {
            indexes.push_back(i);
        }
    }
    if (indexes == m_indexes) {
        if (!m_indexes.empty()) {
            emit dataChanged(index(0), index(count() - 1));
        }
        return;
    }
    beginResetModel();
    m_indexes = std::move(indexes);
    endResetModel();
    emit countChanged();
}

// ---- StickerConfigViewModel ---------------------------------------------------------------------

void StickerConfigViewModel::createModels() {
    RowFilter only = RowFilter::All;
    if (m_batchMode) {
        only = RowFilter::Batch;
    } else if (m_templateMode) {
        only = RowFilter::Template;
    }
    // Qt parent ownership: this view model.
    // NOLINTBEGIN(cppcoreguidelines-owning-memory)
    m_sections = {
        new StickerConfigSectionModel(*this, StickerConfigSection::Lorawan,
                                      settingsOf(lorawanRows, only)),
        new StickerConfigSectionModel(*this, StickerConfigSection::Measurement,
                                      settingsOf(measurementRows, only)),
        new StickerConfigSectionModel(*this, StickerConfigSection::Sensors,
                                      settingsOf(sensorRows, only)),
        new StickerConfigSectionModel(*this, StickerConfigSection::History,
                                      settingsOf(historyRows, only)),
        new StickerConfigSectionModel(*this, StickerConfigSection::Alarms,
                                      settingsOf(alarmRows, only)),
        // Plan 0068: the batch form has no Keys section.
        new StickerConfigSectionModel(*this, StickerConfigSection::Keys,
                                      m_batchMode ? std::vector<const Setting*>{}
                                                  : settingsOf(keyRows, only)),
    };
    m_alarmList = new StickerAlarmListModel(*this);
    // NOLINTEND(cppcoreguidelines-owning-memory)
}

StickerConfigViewModel::StickerConfigViewModel(QObject* parent, TemplateForm /*form*/)
    : QObject(parent), m_templateMode(true) {
    createModels();
}

StickerConfigViewModel::StickerConfigViewModel(QObject* parent, BatchForm /*form*/)
    : QObject(parent), m_batchMode(true) {
    createModels();
    m_read = sticker::proto::ConfigValues{}; // nothing read: every filled-in setting is selected
}

StickerConfigViewModel::StickerConfigViewModel(DeviceTabViewModel* tab)
    : QObject(tab), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr) {
    createModels();
    if (!m_sticker.isNull()) {
        connect(m_sticker, &StickerTabViewModel::ready, this, [this] {
            if (!m_read && !m_reading) {
                doRead(); // the first read of this STICKER
            }
        });
        connect(m_sticker, &StickerTabViewModel::resumed, this, [this] {
            if (!m_read && !m_reading) {
                doRead();
            }
        });
        connect(m_sticker, &StickerTabViewModel::restarted, this, [this] {
            // Never replaces edits or an alarm being edited (ADR-0456).
            if (m_read && !m_reading && !unsavedChanges()) {
                doRead();
            }
        });
        connect(m_sticker, &StickerTabViewModel::changed, this, [this] {
            if (m_sticker->state() == StickerTabViewModel::Idle && m_read) {
                // The tab chooses another device: the form goes.
                m_read.reset();
                m_form = {};
                m_texts.clear();
                m_revealed.clear();
                m_status.clear();
                refreshAll();
                return;
            }
            emit changed(); // canRead, canSave, editable
        });
    }
    if (!m_tab.isNull() && m_tab->wizard() != nullptr) {
        setAlarmWizardHost(m_tab->wizard(), QString::fromLatin1(alarmWizardId));
    }
}

void StickerConfigViewModel::setAlarmWizardHost(WizardViewModel* host, const QString& wizardId) {
    if (!m_wizardHost.isNull()) {
        m_wizardHost->disconnect(this);
    }
    m_wizardHost = host;
    m_wizardId = wizardId;
    if (host != nullptr) {
        connect(host, &WizardViewModel::openChanged, this, &StickerConfigViewModel::changed);
    }
}

StickerConfigSection StickerConfigViewModel::sectionOf(const Setting& setting) {
    if (!setting.group || !setting.onWire) {
        return StickerConfigSection::None;
    }
    const std::string_view name = setting.name;
    if (contains(lorawanRows, name)) {
        return StickerConfigSection::Lorawan;
    }
    if (contains(measurementRows, name)) {
        return StickerConfigSection::Measurement;
    }
    if (contains(sensorRows, name)) {
        return StickerConfigSection::Sensors;
    }
    if (contains(historyRows, name)) {
        return StickerConfigSection::History;
    }
    if (contains(alarmRows, name)) {
        return StickerConfigSection::Alarms;
    }
    if (contains(keyRows, name)) {
        return StickerConfigSection::Keys;
    }
    return StickerConfigSection::None;
}

bool StickerConfigViewModel::excluded(const Setting& setting) {
    return contains(excludedRows, setting.name);
}

// ---- values -----------------------------------------------------------------------------------

const FieldValue* StickerConfigViewModel::formValue(const Setting& s) const {
    return s.group ? m_form.find(*s.group, s.field) : nullptr;
}

const FieldValue* StickerConfigViewModel::readValue(const Setting& s) const {
    return m_read && s.group ? m_read->find(*s.group, s.field) : nullptr;
}

bool StickerConfigViewModel::fieldChanged(const Setting& setting) const {
    if (!m_read) {
        return false;
    }
    const FieldValue* form = formValue(setting);
    const FieldValue* read = readValue(setting);
    if (form == nullptr) {
        // Never set in the form: nothing to write. A template: removed from it.
        return m_templateMode && read != nullptr;
    }
    return read == nullptr || *form != *read;
}

QString StickerConfigViewModel::valueText(const Setting& setting, const FieldValue* value) const {
    if (value == nullptr) {
        return tr("Not set");
    }
    if (setting.secret && !m_revealed.contains(keyOf(setting))) {
        return QString::fromUtf8(mask);
    }
    if (isSensorType(setting)) {
        return texts::sensorTypeText(uintOf(value));
    }
    switch (setting.type) {
    case SettingType::Bool:
        return std::get_if<bool>(value) != nullptr && *std::get_if<bool>(value) ? tr("On")
                                                                                : tr("Off");
    case SettingType::Enum: {
        const std::uint32_t number = uintOf(value);
        const auto it = std::ranges::find(setting.enumValues, number, &sticker::EnumValue::value);
        return it != setting.enumValues.end() ? texts::enumValueText(*it) : QString::number(number);
    }
    case SettingType::Uint: {
        const QString unit = texts::settingUnit(setting);
        const QString number = QString::number(uintOf(value));
        return unit.isEmpty() ? number : QStringLiteral("%1 %2").arg(number, unit);
    }
    case SettingType::Bytes:
        return utf8(sticker::formatSettingValue(setting, *value));
    }
    return {};
}

QString StickerConfigViewModel::hintText(const Setting& setting) {
    if (setting.type == SettingType::Bytes) {
        return tr("%1 hexadecimal digits").arg(setting.size * 2);
    }
    if (setting.type == SettingType::Uint && setting.min && setting.max) {
        return setting.zeroAllowed ? tr("0 or %1–%2").arg(*setting.min).arg(*setting.max)
                                   : QStringLiteral("%1–%2").arg(*setting.min).arg(*setting.max);
    }
    return {};
}

QString StickerConfigViewModel::errorText(const Setting& setting) const {
    const auto it = m_texts.find(keyOf(setting));
    if (it == m_texts.end() ||
        sticker::parseSettingValue(setting, it->second.trimmed().toStdString())) {
        return {};
    }
    // Own texts: the backend's message may repeat the typed value (a key must not be echoed).
    if (setting.type == SettingType::Bytes) {
        return tr("Enter exactly %1 hexadecimal digits.").arg(setting.size * 2);
    }
    if (setting.min && setting.max) {
        return setting.zeroAllowed
                   ? tr("Enter 0 or a whole number from %1 to %2.")
                         .arg(*setting.min)
                         .arg(*setting.max)
                   : tr("Enter a whole number from %1 to %2.").arg(*setting.min).arg(*setting.max);
    }
    return tr("Enter a whole number.");
}

QVariant StickerConfigViewModel::rowValue(const Setting& setting, const std::string& key,
                                          bool hidden, const FieldValue* value) const {
    if (isSensorType(setting) || setting.type == SettingType::Enum) {
        return static_cast<int>(uintOf(value));
    }
    if (setting.type == SettingType::Bool) {
        return value != nullptr && std::get_if<bool>(value) != nullptr && *std::get_if<bool>(value);
    }
    if (hidden) {
        return value != nullptr || m_texts.contains(key) ? QString::fromUtf8(mask) : QString();
    }
    if (const auto it = m_texts.find(key); it != m_texts.end()) {
        return it->second;
    }
    return value != nullptr ? utf8(sticker::formatSettingValue(setting, *value)) : QString();
}

QVariant StickerConfigViewModel::rowData(const Setting& setting, int role) const {
    using Role = StickerConfigSectionModel::Role;
    const std::string key = keyOf(setting);
    const bool hidden = setting.secret && !m_revealed.contains(key);
    const FieldValue* value = formValue(setting);
    switch (static_cast<Role>(role)) {
    case Role::KeyRole:
        return utf8(key);
    case Role::LabelRole:
        return texts::settingLabel(setting);
    case Role::EditorRole:
        return editorOf(setting);
    case Role::ValueRole:
        return rowValue(setting, key, hidden, value);
    case Role::ReadValueRole:
        return m_read && !m_batchMode ? valueText(setting, readValue(setting)) : QString();
    case Role::ChangedRole:
        return fieldChanged(setting) || (m_texts.contains(key) && !errorText(setting).isEmpty());
    case Role::ValidRole:
        return errorText(setting).isEmpty();
    case Role::ErrorRole:
        return errorText(setting);
    case Role::OptionsRole:
        return optionsOf(setting, value);
    case Role::UnitRole:
        return texts::settingUnit(setting);
    case Role::HintRole:
        return hintText(setting);
    case Role::SecretRole:
        return setting.secret;
    case Role::RevealedRole:
        return !hidden;
    case Role::SelectedRole:
        return value != nullptr || m_texts.contains(key);
    }
    return {};
}

void StickerConfigViewModel::setFormField(const Setting& setting, FieldValue value) {
    if (!setting.group) {
        return;
    }
    m_form.set(*setting.group, setting.field, std::move(value));
}

void StickerConfigViewModel::setRowValue(const Setting& setting, const QVariant& value) {
    if (!m_read || !setting.group || !setting.nfcWritable || excluded(setting) ||
        (m_templateMode && !templateField(setting)) ||
        (m_batchMode && (!device::batchSelectable(setting) || !editable()))) {
        return;
    }
    const std::string key = keyOf(setting);
    if (setting.secret && !m_revealed.contains(key)) {
        return; // a masked key is not edited
    }
    if (isSensorType(setting) || setting.type == SettingType::Enum) {
        setFormField(setting, static_cast<std::uint32_t>(value.toUInt()));
    } else if (setting.type == SettingType::Bool) {
        setFormField(setting, value.toBool());
    } else {
        const QString text = value.toString();
        const QString trimmed = text.trimmed();
        const FieldValue* read = readValue(setting);
        if (trimmed.isEmpty() && (read == nullptr || m_templateMode)) {
            // Back to "not set": nothing to write.
            m_texts.erase(key);
            if (m_form.groups.contains(*setting.group)) {
                m_form.groups.at(*setting.group).erase(setting.field);
            }
        } else if (auto parsed = sticker::parseSettingValue(setting, trimmed.toStdString());
                   parsed) {
            m_texts[key] = text; // as typed (the field does not jump while typing)
            setFormField(setting, std::move(*parsed));
        } else {
            m_texts[key] = text; // invalid: the form keeps its last valid value
        }
    }
    m_status.clear();
    refreshAll();
}

void StickerConfigViewModel::setRowSelected(const Setting& setting, bool selected) {
    if (!m_batchMode || !setting.group || !device::batchSelectable(setting) || !editable()) {
        return;
    }
    if (!selected) {
        m_texts.erase(keyOf(setting));
        if (m_form.groups.contains(*setting.group)) {
            m_form.groups.at(*setting.group).erase(setting.field);
        }
    } else if (formValue(setting) == nullptr) {
        if (setting.type == SettingType::Bool) {
            setFormField(setting, false);
        } else if (setting.type == SettingType::Enum && !setting.enumValues.empty()) {
            setFormField(setting, setting.enumValues.front().value);
        } else {
            return; // a number or hex field is ticked by typing its value
        }
    }
    m_status.clear();
    refreshAll();
}

void StickerConfigViewModel::setRevealed(const Setting& setting, bool shown) {
    if (!setting.secret) {
        return;
    }
    if (shown) {
        m_revealed.insert(keyOf(setting));
    } else {
        m_revealed.erase(keyOf(setting));
    }
    refreshAll();
}

bool StickerConfigViewModel::hasChanges() const { return changedCount() > 0; }

bool StickerConfigViewModel::valid() const {
    return std::ranges::all_of(m_texts, [](const auto& entry) {
        const Setting* setting = sticker::findSetting(entry.first);
        return setting == nullptr ||
               sticker::parseSettingValue(*setting, entry.second.trimmed().toStdString());
    });
}

int StickerConfigViewModel::changedCount() const {
    if (!m_read) {
        return 0;
    }
    int count = 0;
    for (const Setting& setting : sticker::settings()) {
        if (!setting.group || !setting.onWire || excluded(setting)) {
            continue;
        }
        if (fieldChanged(setting) || !errorText(setting).isEmpty()) {
            ++count;
        }
    }
    return count;
}

sticker::proto::ConfigValues StickerConfigViewModel::pendingChanges() const {
    sticker::proto::ConfigValues changes;
    if (!m_read) {
        return changes;
    }
    for (const Setting& setting : sticker::settings()) {
        if (!setting.group || !setting.onWire || !setting.nfcWritable || excluded(setting) ||
            !fieldChanged(setting)) {
            continue;
        }
        changes.set(*setting.group, setting.field, *formValue(setting));
    }
    return changes;
}

int StickerConfigViewModel::framesNeeded() const {
    if (m_batchMode) {
        // Plan 0068: the frames of one STICKER when every selected setting differs.
        const device::StickerBatchSelection selection = batchSelection();
        if (selection.empty()) {
            return 0;
        }
        sticker::proto::ConfigValues write = selection.settings;
        write.merge(selection.alarmRules);
        return static_cast<int>(
            sticker::splitSetParam(write, true, selection.replaceAlarms).size());
    }
    const sticker::proto::ConfigValues changes = pendingChanges();
    return changes.empty() ? 0
                           : static_cast<int>(sticker::splitSetParam(changes, true, false).size());
}

QString StickerConfigViewModel::framesText() const {
    const int frames = framesNeeded();
    return frames == 0 ? QString() : tr("NFC messages to write: %1").arg(frames);
}

QString StickerConfigViewModel::changesText() const {
    if (m_batchMode) {
        return selectionText();
    }
    const int count = changedCount();
    return count == 0 ? tr("No changes") : tr("Changed settings: %1").arg(count);
}

bool StickerConfigViewModel::editable() const {
    if (m_templateMode) {
        return m_read.has_value();
    }
    if (m_batchMode) {
        return m_read.has_value() && !m_locked;
    }
    return m_read && !m_saving && !m_reading && !m_sticker.isNull() &&
           m_sticker->state() == StickerTabViewModel::Ready;
}

bool StickerConfigViewModel::canRead() const {
    return !m_sticker.isNull() && m_sticker->canRun() && !m_reading && !m_saving;
}

bool StickerConfigViewModel::canSave() const {
    return m_read && valid() && !m_reading && !m_saving && !m_sticker.isNull() &&
           m_sticker->canRun() && !pendingChanges().empty();
}

bool StickerConfigViewModel::canRevert() const { return m_read && !m_saving && unsavedChanges(); }

bool StickerConfigViewModel::canAddAlarm() const {
    return m_read && !m_saving && firstFreeAlarm().has_value();
}

bool StickerConfigViewModel::alarmWizardOpen() const {
    return !m_wizardHost.isNull() && m_wizardHost->isOpen() &&
           m_wizardHost->wizardId() == m_wizardId;
}

bool StickerConfigViewModel::unsavedChanges() const { return hasChanges() || alarmWizardOpen(); }

QString StickerConfigViewModel::unsavedText() const {
    const bool changes = hasChanges();
    const bool wizard = alarmWizardOpen();
    if (changes && wizard) {
        return tr("The configuration has changes that are not saved to the STICKER, and an alarm "
                  "is being edited. Discard them?");
    }
    if (changes) {
        return tr("The configuration has changes that are not saved to the STICKER. Discard "
                  "them?");
    }
    if (wizard) {
        return tr("An alarm is being edited and is not in the configuration yet. Discard it?");
    }
    return {};
}

// ---- History ----------------------------------------------------------------------------------

std::optional<sticker::proto::Bytes> StickerConfigViewModel::historyValue() const {
    const Setting* setting = sticker::findSetting(historyChannelsName);
    const FieldValue* value = setting != nullptr ? formValue(*setting) : nullptr;
    if (value == nullptr) {
        return std::nullopt;
    }
    const auto* bytes = std::get_if<sticker::proto::Bytes>(value);
    return bytes != nullptr ? std::optional(*bytes) : std::nullopt;
}

QVariantList StickerConfigViewModel::historyChannels() const {
    if (!m_read) {
        return {};
    }
    const std::vector<std::uint32_t> selected = historyEntries(historyValue());
    const bool full = selected.size() >= formats::historyChannelsSize;
    if (m_templateMode || m_batchMode) {
        return templateHistoryRows(selected, full);
    }
    return deviceHistoryRows(slotTypes(), selected, full);
}

bool StickerConfigViewModel::historyChannelsChanged() const {
    const Setting* setting = sticker::findSetting(historyChannelsName);
    return setting != nullptr && fieldChanged(*setting);
}

void StickerConfigViewModel::setHistoryChannel(int entry, bool recorded) {
    const Setting* setting = sticker::findSetting(historyChannelsName);
    if (!m_read || setting == nullptr || entry < 0 || entry > 0xFE ||
        (m_batchMode && !editable())) {
        return;
    }
    std::vector<std::byte> entries;
    if (const auto value = historyValue()) {
        for (const std::byte b : *value) {
            if (std::to_integer<int>(b) != formats::historyUnusedEntry &&
                std::to_integer<int>(b) != entry) {
                entries.push_back(b);
            }
        }
    }
    if (recorded) {
        if (entries.size() >= formats::historyChannelsSize) {
            return; // 24 values at most
        }
        entries.push_back(static_cast<std::byte>(entry));
    }
    std::optional<sticker::proto::Bytes> normalized = formats::normalizeHistoryChannels(entries);
    // An empty selection is all 0xFF (an empty value must never be written).
    setFormField(*setting, normalized
                               ? std::move(*normalized)
                               : sticker::proto::Bytes(formats::historyChannelsSize,
                                                       std::byte{formats::historyUnusedEntry}));
    m_status.clear();
    refreshAll();
}

QString StickerConfigViewModel::coverageText() const {
    const Setting* enable = sticker::findSetting(historyEnableName);
    const Setting* interval = sticker::findSetting(intervalReportName);
    const FieldValue* on = enable != nullptr ? formValue(*enable) : nullptr;
    if (on == nullptr || std::get_if<bool>(on) == nullptr || !*std::get_if<bool>(on) ||
        interval == nullptr) {
        return {};
    }
    const auto value = historyValue();
    const auto bytes = formats::historyRecordBytes(
        value ? std::span<const std::byte>(*value) : std::span<const std::byte>(), slotTypes());
    const auto coverage =
        bytes ? formats::historyCoverage(*bytes, uintOf(formValue(*interval))) : std::nullopt;
    if (!coverage) {
        return {};
    }
    const formats::HistorySpanLabel label = formats::historySpanLabel(coverage->spanSeconds());
    const auto count = static_cast<qulonglong>(label.count);
    QString span;
    switch (label.unit) {
    case formats::HistorySpanUnit::Hours:
        span = tr("%1 h").arg(count);
        break;
    case formats::HistorySpanUnit::Days:
        span = tr("%1 d").arg(count);
        break;
    case formats::HistorySpanUnit::Weeks:
        span = tr("%1 wk").arg(count);
        break;
    case formats::HistorySpanUnit::Months:
        span = tr("%1 mo").arg(count);
        break;
    case formats::HistorySpanUnit::Years:
        span = tr("%1 yr").arg(count);
        break;
    }
    return tr("The STICKER keeps about %1 of history.").arg(span);
}

QString StickerConfigViewModel::coverageDetail() const {
    if (coverageText().isEmpty()) {
        return {};
    }
    const Setting* interval = sticker::findSetting(intervalReportName);
    const auto value = historyValue();
    const auto bytes = formats::historyRecordBytes(
        value ? std::span<const std::byte>(*value) : std::span<const std::byte>(), slotTypes());
    const auto coverage = formats::historyCoverage(bytes.value_or(0), uintOf(formValue(*interval)));
    if (!coverage) {
        return {};
    }
    return tr("%1 B per record · %2 records · %3 s report interval")
        .arg(static_cast<qulonglong>(coverage->recordBytes))
        .arg(static_cast<qulonglong>(coverage->records))
        .arg(coverage->intervalS);
}

// ---- Alarms -----------------------------------------------------------------------------------

std::optional<formats::AlarmRule> StickerConfigViewModel::alarm(std::uint32_t index) const {
    const Setting* setting = alarmSetting(index);
    const FieldValue* value = setting != nullptr ? formValue(*setting) : nullptr;
    const auto* bytes = value != nullptr ? std::get_if<sticker::proto::Bytes>(value) : nullptr;
    return bytes != nullptr ? formats::decodeAlarmRule(*bytes) : std::nullopt;
}

std::optional<formats::AlarmRule> StickerConfigViewModel::readAlarm(std::uint32_t index) const {
    const Setting* setting = alarmSetting(index);
    const FieldValue* value = setting != nullptr ? readValue(*setting) : nullptr;
    const auto* bytes = value != nullptr ? std::get_if<sticker::proto::Bytes>(value) : nullptr;
    return bytes != nullptr ? formats::decodeAlarmRule(*bytes) : std::nullopt;
}

bool StickerConfigViewModel::alarmChanged(std::uint32_t index) const {
    const Setting* setting = alarmSetting(index);
    return setting != nullptr && fieldChanged(*setting) && alarm(index) != readAlarm(index);
}

std::optional<std::uint32_t> StickerConfigViewModel::firstFreeAlarm() const {
    for (std::uint32_t i = 0; i < formats::alarmRuleCount; ++i) {
        if (!alarm(i)) {
            return i;
        }
    }
    return std::nullopt;
}

std::vector<formats::AlarmRule> StickerConfigViewModel::alarmsExcept(std::uint32_t index) const {
    std::vector<formats::AlarmRule> rules;
    for (std::uint32_t i = 0; i < formats::alarmRuleCount; ++i) {
        if (i == index) {
            continue;
        }
        if (auto rule = alarm(i)) {
            rules.push_back(*rule);
        }
    }
    return rules;
}

formats::SlotTypes StickerConfigViewModel::slotTypes() const {
    formats::SlotTypes types{};
    for (std::uint32_t slot = 1; slot <= formats::alarmSlotMax; ++slot) {
        const std::string name = "sensor" + std::to_string(slot) + "_type";
        const Setting* setting = sticker::findSetting(name);
        types.at(slot - 1) = setting != nullptr ? uintOf(formValue(*setting)) : 0;
    }
    return types;
}

bool StickerConfigViewModel::setAlarm(std::uint32_t index, const formats::AlarmRule& rule) {
    const Setting* setting = alarmSetting(index);
    if (!m_read || setting == nullptr || index >= formats::alarmRuleCount) {
        return false;
    }
    setFormField(*setting, formats::encodeAlarmRule(rule));
    if (m_batchMode) {
        m_replaceAlarms = true; // plan 0068: a filled-in alarm selects the table
    }
    m_status.clear();
    refreshAll();
    return true;
}

void StickerConfigViewModel::setAlarmEnabled(int index, bool enabled) {
    if (index < 0 || !editable()) {
        return;
    }
    auto rule = alarm(static_cast<std::uint32_t>(index));
    if (!rule || rule->enabled == enabled) {
        return;
    }
    rule->enabled = enabled;
    (void)setAlarm(static_cast<std::uint32_t>(index), *rule);
}

void StickerConfigViewModel::deleteAlarm(int index) {
    const Setting* setting = index >= 0 ? alarmSetting(static_cast<std::uint32_t>(index)) : nullptr;
    if (!m_read || setting == nullptr || !alarm(static_cast<std::uint32_t>(index))) {
        return;
    }
    // A read rule is cleared with 18 zero bytes; a rule added in the form only goes away (and a
    // template's rule leaves the template).
    if (readValue(*setting) != nullptr && !m_templateMode) {
        setFormField(*setting, formats::emptyAlarmRule());
    } else if (m_form.groups.contains(ConfigGroup::Alarms)) {
        m_form.groups.at(ConfigGroup::Alarms).erase(setting->field);
    }
    m_status.clear();
    refreshAll();
}

// ---- reading, saving, the guard ---------------------------------------------------------------

void StickerConfigViewModel::readFromDevice() {
    if (!canRead()) {
        return;
    }
    if (unsavedChanges()) {
        emit discardConfirmationNeeded(QStringLiteral("read"), unsavedText());
        return;
    }
    doRead();
}

void StickerConfigViewModel::revert() {
    if (!m_read || m_saving) {
        return;
    }
    if (unsavedChanges()) {
        emit discardConfirmationNeeded(QStringLiteral("revert"), unsavedText());
    }
}

void StickerConfigViewModel::confirmDiscard(const QString& action) {
    discardChanges();
    if (action == QLatin1String("read")) {
        if (canRead()) {
            doRead();
        }
    } else if (action.startsWith(QLatin1String("page:")) && !m_tab.isNull()) {
        m_tab->setCurrentPage(action.mid(5));
    }
}

void StickerConfigViewModel::discardChanges() {
    if (alarmWizardOpen()) {
        m_wizardHost->cancel(); // ADR-0456: Discard cancels the alarm wizard
    }
    doRevert();
}

bool StickerConfigViewModel::guardPageLeave(const QString& target) {
    if (!hasChanges()) {
        return true;
    }
    emit discardConfirmationNeeded(QStringLiteral("page:") + target, unsavedText());
    return false;
}

void StickerConfigViewModel::doRevert() {
    if (!m_read) {
        return;
    }
    m_form = *m_read;
    m_texts.clear();
    m_status.clear();
    refreshAll();
}

void StickerConfigViewModel::doRead() {
    if (m_sticker.isNull() || m_reading) {
        return;
    }
    const QPointer<StickerConfigViewModel> self(this);
    const bool submitted = m_sticker->submit<sticker::proto::ConfigValues>(
        QStringLiteral("get-config"),
        [](sticker::StickerClient& client) { return client.config(); },
        [this, self](Result<sticker::proto::ConfigValues> result) {
            if (self) {
                onReadDone(std::move(result));
            }
        });
    if (submitted) {
        m_reading = true;
        m_error = ErrorInfo();
        emit changed(); // the status of a save stays until the next edit
    }
}

void StickerConfigViewModel::onReadDone(Result<sticker::proto::ConfigValues> result) {
    m_reading = false;
    if (!result) {
        qCInfo(lcGui) << "STICKER config: read failed:" << toQString(idOf(result.error().code));
        m_error = ErrorInfo(result.error());
        emit changed();
        return;
    }
    qCInfo(lcGui) << "STICKER config: read" << result->fieldCount() << "fields";
    m_read = std::move(*result);
    m_form = *m_read;
    m_texts.clear();
    m_error = ErrorInfo();
    refreshAll();
}

void StickerConfigViewModel::save() {
    if (!canSave()) {
        return;
    }
    sticker::proto::ConfigValues changes = pendingChanges();
    qCInfo(lcGui) << "STICKER config: saving" << changes.fieldCount() << "fields in"
                  << framesNeeded() << "frames";
    const QPointer<StickerConfigViewModel> self(this);
    const bool submitted = m_sticker->submit<sticker::SetParamResult>(
        QStringLiteral("set-param"),
        [changes](sticker::StickerClient& client) {
            return client.setParam(changes, /*save=*/true);
        },
        [this, self, changes](Result<sticker::SetParamResult> result) {
            if (self) {
                onSaved(std::move(result), changes);
            }
        });
    if (!submitted) {
        return;
    }
    m_saving = true;
    m_error = ErrorInfo();
    m_status.clear();
    if (!m_tab.isNull()) {
        m_tab->setBusy(QString::fromLatin1(pageId), tr("Saving the configuration to the STICKER"),
                       tr("The configuration is being saved to the STICKER. Cancel it and close "
                          "the tab?"),
                       [this] { cancelSave(); });
    }
    emit changed();
}

void StickerConfigViewModel::cancelSave() {
    if (m_saving && !m_sticker.isNull()) {
        m_sticker->cancelOperations(); // non-blocking; the save ends with `cancelled`
    }
}

void StickerConfigViewModel::onSaved(Result<sticker::SetParamResult> result,
                                     const sticker::proto::ConfigValues& sent) {
    m_saving = false;
    if (!m_tab.isNull()) {
        m_tab->clearBusy(QString::fromLatin1(pageId));
    }
    if (!result) {
        qCInfo(lcGui) << "STICKER config: save failed:" << toQString(idOf(result.error().code));
        m_error = ErrorInfo(result.error());
        emit changed();
        return;
    }
    // The device holds the written values now; the form equals them.
    if (m_read) {
        m_read->merge(sent);
    }
    m_texts.clear();
    const bool back = result->restart && result->restart->backOnline;
    m_status = back ? tr("Saved. The STICKER restarted with the new configuration.")
                    : tr("Saved. The STICKER has not answered after its restart yet; read it "
                         "again later.");
    refreshAll();
    if (back && !m_sticker.isNull()) {
        m_sticker->restarted(); // signal: the pages (and this form) read again
    }
}

void StickerConfigViewModel::dismissError() {
    m_error = ErrorInfo();
    emit changed();
}

void StickerConfigViewModel::refreshAll() {
    for (StickerConfigSectionModel* section : m_sections) {
        section->refresh();
    }
    m_alarmList->rebuild();
    emit changed();
}

// ---- plan 0043 step 4: config files ----------------------------------------------------------

bool StickerConfigViewModel::canExport() const {
    return !m_templateMode && m_read && !m_sticker.isNull() && m_sticker->serial() && !m_saving;
}

bool StickerConfigViewModel::canImport() const {
    return !m_templateMode && !m_batchMode && editable();
}

std::vector<formats::DeviceConfig> StickerConfigViewModel::exportDevices() const {
    std::vector<formats::DeviceConfig> devices;
    if (!m_read || m_sticker.isNull()) {
        return devices;
    }
    const std::optional<std::uint32_t> serial = m_sticker->serial();
    if (!serial) {
        return devices;
    }
    formats::DeviceConfig device;
    device.serial = *serial;
    if (!m_sticker->name().isEmpty()) {
        device.name = m_sticker->name().toStdString();
    }
    if (const auto& basic = m_sticker->basicInfo()) {
        device.firmware = m_sticker->firmware().toStdString();
        device.configVersion = basic->configVersion;
    }
    device.config = *m_read;
    devices.push_back(std::move(device));
    return devices;
}

QString StickerConfigViewModel::exportFileName() const {
    const std::vector<formats::DeviceConfig> devices = exportDevices();
    return devices.empty()
               ? QString()
               : utf8(formats::configExportFilename(devices, std::chrono::system_clock::now()));
}

bool StickerConfigViewModel::exportToFile(const QUrl& url) {
    const std::vector<formats::DeviceConfig> devices = exportDevices();
    if (!canExport() || devices.empty()) {
        return false;
    }
    const QString path = files::localPath(url);
    // Every section: a LoRaWAN-only export would carry the keys (config_file.h).
    const std::string text =
        path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive)
            ? formats::buildConfigExportCsv(devices, formats::allExportSections())
            : formats::buildConfigExportJson(devices, files::isoNow(),
                                             formats::allExportSections());
    if (const Status written = files::writeTextFile(path, text); !written) {
        qCInfo(lcGui) << "STICKER config: export failed:" << toQString(idOf(written.error().code));
        m_error = ErrorInfo(written.error());
        emit changed();
        return false;
    }
    qCInfo(lcGui) << "STICKER config: exported";
    m_error = ErrorInfo();
    m_status = tr("Configuration exported to %1.").arg(files::fileName(path));
    emit changed();
    return true;
}

bool StickerConfigViewModel::importFromFile(const QUrl& url) {
    if (!canImport() || m_sticker.isNull()) {
        return false;
    }
    const std::optional<std::uint32_t> stickerSerial = m_sticker->serial();
    if (!stickerSerial) {
        return false;
    }
    const std::uint32_t serial = *stickerSerial;
    Result<formats::ConfigFile> file = formats::readConfigFile(files::fsPath(url));
    if (!file) {
        qCInfo(lcGui) << "STICKER config: import failed:" << toQString(idOf(file.error().code));
        m_error = ErrorInfo(file.error());
        emit changed();
        return false;
    }
    // As the CLI's `config set --from`: the entry of this serial, else the only one.
    const formats::ImportedConfig* entry = nullptr;
    for (const formats::ImportedConfig& device : file->devices) {
        if (device.serial == serial || (!device.serial && file->devices.size() == 1)) {
            entry = &device;
        }
    }
    if (entry == nullptr && file->devices.size() == 1) {
        entry = &file->devices.front();
    }
    if (entry == nullptr) {
        m_error = ErrorInfo(
            makeError(ErrorCode::UsageInvalidArgument,
                      std::format("the file has no configuration for STICKER {}", serial)));
        emit changed();
        return false;
    }
    int fields = 0;
    for (const auto& [group, values] : entry->config.groups) {
        for (const auto& [field, value] : values) {
            const Setting* setting = sticker::findSetting(group, field);
            // Form rows, the alarm rules and the recorded values; nothing else the form leaves
            // out (identity, keys a file never carries, the vendor-only fields).
            if (setting == nullptr || !setting->onWire || !setting->nfcWritable ||
                excluded(*setting)) {
                continue;
            }
            m_texts.erase(keyOf(*setting));
            setFormField(*setting, value);
            ++fields;
        }
    }
    m_importNotes.clear();
    for (const formats::ConfigNote& note : entry->notes) {
        if (std::cmp_greater_equal(m_importNotes.size(), maxImportNotes)) {
            break;
        }
        m_importNotes.append(utf8(formats::configNoteText(note)));
    }
    qCInfo(lcGui) << "STICKER config: imported" << fields << "fields";
    m_error = ErrorInfo();
    m_status = tr("Imported from %1. Check the changes, then save them to the STICKER.")
                   .arg(files::fileName(files::localPath(url)));
    refreshAll();
    return true;
}

void StickerConfigViewModel::dismissImportNotes() {
    m_importNotes.clear();
    emit changed();
}

// ---- plan 0043 step 2: the template form ----------------------------------------------------

void StickerConfigViewModel::loadTemplate(const sticker::proto::ConfigValues& config) {
    m_read = formats::curateTemplate(config, formats::allTemplateSections());
    m_form = *m_read;
    m_texts.clear();
    m_status.clear();
    m_error = ErrorInfo();
    refreshAll();
}

sticker::proto::ConfigValues StickerConfigViewModel::templateValues() const {
    return formats::curateTemplate(m_form, formats::allTemplateSections());
}

void StickerConfigViewModel::clearForm() {
    m_read.reset();
    m_form = {};
    m_texts.clear();
    m_status.clear();
    m_error = ErrorInfo();
    refreshAll();
}

// ---- plan 0068 A3: the batch form ---------------------------------------------------------------

void StickerConfigViewModel::setReplaceAlarms(bool replace) {
    if (!m_batchMode || replace == m_replaceAlarms || !editable()) {
        return;
    }
    m_replaceAlarms = replace;
    refreshAll();
}

int StickerConfigViewModel::alarmCount() const {
    int count = 0;
    for (std::uint32_t i = 0; i < formats::alarmRuleCount; ++i) {
        count += alarm(i) ? 1 : 0;
    }
    return count;
}

QString StickerConfigViewModel::replaceAlarmsText() const {
    return tr("Replace all alarms with the ones below (%1)").arg(alarmCount());
}

bool StickerConfigViewModel::historyChannelsSelected() const { return historyValue().has_value(); }

void StickerConfigViewModel::clearHistoryChannels() {
    const Setting* setting = sticker::findSetting(historyChannelsName);
    if (setting != nullptr) {
        setRowSelected(*setting, false);
    }
}

device::StickerBatchSelection StickerConfigViewModel::batchSelection() const {
    device::StickerBatchSelection selection;
    if (!m_batchMode || !valid()) {
        return selection;
    }
    for (const auto& [group, fields] : m_form.groups) {
        for (const auto& [field, value] : fields) {
            const Setting* setting = sticker::findSetting(group, field);
            if (setting == nullptr) {
                continue;
            }
            if (device::isAlarmRule(*setting)) {
                if (m_replaceAlarms && alarm(field - formats::alarmRuleField(0))) {
                    selection.alarmRules.set(group, field, value);
                }
            } else if (device::batchSelectable(*setting)) {
                selection.settings.set(group, field, value);
            }
        }
    }
    selection.replaceAlarms = m_replaceAlarms;
    return selection;
}

int StickerConfigViewModel::selectedCount() const {
    if (!m_batchMode) {
        return changedCount();
    }
    int invalid = 0;
    for (const auto& [key, text] : m_texts) {
        const Setting* setting = sticker::findSetting(key);
        invalid += setting != nullptr &&
                           !sticker::parseSettingValue(*setting, text.trimmed().toStdString())
                       ? 1
                       : 0;
    }
    device::StickerBatchSelection selection;
    for (const auto& [group, fields] : m_form.groups) {
        for (const auto& [field, value] : fields) {
            const Setting* setting = sticker::findSetting(group, field);
            if (setting != nullptr && device::batchSelectable(*setting)) {
                selection.settings.set(group, field, value);
            }
        }
    }
    selection.replaceAlarms = m_replaceAlarms;
    return static_cast<int>(selection.count()) + invalid;
}

QString StickerConfigViewModel::selectionText() const {
    const int count = selectedCount();
    return count == 0 ? tr("Nothing is selected yet. Fill in the settings to change, or fill the "
                           "form from a template or a file.")
                      : tr("Settings to change on every STICKER: %1").arg(count);
}

void StickerConfigViewModel::dismissFillNotes() {
    m_fillNotes.clear();
    emit changed();
}

namespace {

// The notes about the settings a template / file had that a batch does not take.
QStringList droppedNotes(const std::vector<std::string>& dropped) {
    QStringList notes;
    // ADR-0469: the settings of one STICKER (DevEUI, JoinEUI, DevAddr, LoRaWAN keys) by their
    // labels; the other left-out settings by name.
    QStringList perDevice;
    QStringList others;
    for (const std::string& name : dropped) {
        const Setting* setting = sticker::findSetting(name);
        if (setting != nullptr && sticker::isPerDeviceSetting(*setting)) {
            perDevice.append(texts::settingLabel(*setting));
        } else {
            others.append(utf8(name));
        }
    }
    if (!perDevice.isEmpty()) {
        notes.append(StickerConfigViewModel::tr("Not taken over, they belong to one STICKER: %1")
                         .arg(perDevice.join(QStringLiteral(", "))));
    }
    if (!others.isEmpty()) {
        notes.append(StickerConfigViewModel::tr(
                         "Left out (1-Wire slots and settings that cannot be changed in a "
                         "batch): %1")
                         .arg(others.join(QStringLiteral(", "))));
    }
    return notes;
}

} // namespace

int StickerConfigViewModel::fillFrom(const sticker::proto::ConfigValues& config,
                                     const QStringList& notes) {
    if (!m_batchMode || !editable()) {
        return 0;
    }
    const device::BatchSelectionFromConfig from = device::batchSelectionFrom(config);
    for (const auto& [group, fields] : from.selection.settings.groups) {
        for (const auto& [field, value] : fields) {
            const Setting* setting = sticker::findSetting(group, field);
            if (setting != nullptr) {
                m_texts.erase(keyOf(*setting));
            }
            m_form.set(group, field, value);
        }
    }
    if (from.selection.replaceAlarms) {
        if (m_form.groups.contains(ConfigGroup::Alarms)) {
            auto& alarms = m_form.groups.at(ConfigGroup::Alarms);
            for (std::uint32_t i = 0; i < formats::alarmRuleCount; ++i) {
                alarms.erase(formats::alarmRuleField(i));
            }
        }
        for (const auto& [group, fields] : from.selection.alarmRules.groups) {
            for (const auto& [field, value] : fields) {
                m_form.set(group, field, value);
            }
        }
        m_replaceAlarms = true;
    }
    m_fillNotes = notes.mid(0, static_cast<qsizetype>(maxImportNotes));
    m_fillNotes.append(droppedNotes(from.dropped));
    m_status.clear();
    refreshAll();
    return static_cast<int>(from.selection.count());
}

void StickerConfigViewModel::setLocked(bool locked) {
    if (locked != m_locked) {
        m_locked = locked;
        refreshAll();
    }
}

void StickerConfigViewModel::retranslate() {
    for (StickerConfigSectionModel* section : m_sections) {
        section->retranslate();
    }
    m_alarmList->rebuild();
    emit changed();
}

} // namespace hwio::gui
