#include "viewmodels/sticker/sticker_template_apply.h"

#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/sticker_config_texts.h"

#include <QCoreApplication>
#include <QString>
#include <QStringLiteral>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qttranslation.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace hwio::gui::sticker_template_apply {

namespace {

using sticker::Setting;
using sticker::SettingType;
using sticker::proto::ConfigGroup;
using sticker::proto::ConfigValues;
using sticker::proto::FieldValue;
namespace formats = sticker::formats;
namespace texts = sticker_config_texts;

QString translated(const char* text) {
    return QCoreApplication::translate("hwio::gui::StickerTemplateApply", text);
}

std::uint32_t uintOf(const FieldValue* value) {
    if (value != nullptr) {
        if (const auto* number = std::get_if<std::uint32_t>(value)) {
            return *number;
        }
    }
    return 0;
}

std::optional<formats::AlarmRule> ruleOf(const FieldValue* value) {
    const auto* bytes = value != nullptr ? std::get_if<sticker::proto::Bytes>(value) : nullptr;
    return bytes != nullptr ? formats::decodeAlarmRule(*bytes) : std::nullopt;
}

QString ruleText(const std::optional<formats::AlarmRule>& rule) {
    if (!rule) {
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerTemplateApply", "None"));
    }
    const QString condition = texts::alarmConditionText(*rule);
    const QString target = texts::alarmTargetText(*rule);
    const QString text =
        condition.isEmpty() ? target : QStringLiteral("%1 · %2").arg(target, condition);
    return rule->enabled
               ? text
               : translated(QT_TRANSLATE_NOOP("hwio::gui::StickerTemplateApply", "%1 (off)"))
                     .arg(text);
}

bool isSensorType(const Setting& setting) {
    return setting.group == ConfigGroup::Sensors && setting.name.starts_with("sensor") &&
           setting.name.ends_with("_type");
}

} // namespace

QString valueText(const Setting& setting, const FieldValue* value) {
    if (value == nullptr) {
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerTemplateApply", "Not set"));
    }
    if (isSensorType(setting)) {
        return texts::sensorTypeText(uintOf(value));
    }
    switch (setting.type) {
    case SettingType::Bool:
        return std::get_if<bool>(value) != nullptr && *std::get_if<bool>(value)
                   ? translated(QT_TRANSLATE_NOOP("hwio::gui::StickerTemplateApply", "On"))
                   : translated(QT_TRANSLATE_NOOP("hwio::gui::StickerTemplateApply", "Off"));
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
        return QString::fromStdString(sticker::formatSettingValue(setting, *value));
    }
    return {};
}

bool replacesAlarms(const ConfigValues& templ) {
    return formats::templateSections(templ).contains(formats::TemplateSection::Alarms);
}

std::vector<Difference> differences(const ConfigValues& device, const ConfigValues& templ) {
    std::vector<Difference> rows;
    for (const auto& [group, fields] : templ.groups) {
        for (const auto& [field, value] : fields) {
            if (group == ConfigGroup::Alarms && field >= formats::alarmRuleField(0) &&
                field < formats::alarmRuleField(0) + formats::alarmRuleCount) {
                continue; // the rules below
            }
            const Setting* setting = sticker::findSetting(group, field);
            if (setting == nullptr || rows.size() >= maxDifferences) {
                continue;
            }
            const FieldValue* current = device.find(group, field);
            rows.push_back(Difference{.setting = texts::settingLabel(*setting),
                                      .deviceValue = valueText(*setting, current),
                                      .newValue = valueText(*setting, &value),
                                      .changed = current == nullptr || *current != value});
        }
    }
    if (replacesAlarms(templ)) {
        // alarm_replace: the table becomes the template's rules.
        for (std::uint32_t index = 0; index < formats::alarmRuleCount; ++index) {
            const std::uint32_t field = formats::alarmRuleField(index);
            const std::optional<formats::AlarmRule> before =
                ruleOf(device.find(ConfigGroup::Alarms, field));
            const std::optional<formats::AlarmRule> after =
                ruleOf(templ.find(ConfigGroup::Alarms, field));
            if (!before && !after) {
                continue;
            }
            rows.push_back(Difference{
                .setting =
                    translated(QT_TRANSLATE_NOOP("hwio::gui::StickerTemplateApply", "Alarm %1"))
                        .arg(index + 1),
                .deviceValue = ruleText(before),
                .newValue = after ? ruleText(after)
                                  : translated(QT_TRANSLATE_NOOP("hwio::gui::StickerTemplateApply",
                                                                 "Removed")),
                .changed = before != after});
        }
    }
    return rows;
}

QVariantList differenceRows(const std::vector<Difference>& rows) {
    QVariantList list;
    for (const bool changedFirst : {true, false}) {
        for (const Difference& row : rows) {
            if (row.changed != changedFirst) {
                continue;
            }
            list.append(QVariantMap{{QStringLiteral("setting"), row.setting},
                                    {QStringLiteral("device"), row.deviceValue},
                                    {QStringLiteral("value"), row.newValue},
                                    {QStringLiteral("changed"), row.changed}});
        }
    }
    return list;
}

std::size_t changedCount(const std::vector<Difference>& rows) {
    return static_cast<std::size_t>(std::ranges::count(rows, true, &Difference::changed));
}

Result<sticker::SetParamResult> apply(sticker::StickerClient& client, const ConfigValues& templ) {
    return client.setParam(templ, /*save=*/true, replacesAlarms(templ));
}

} // namespace hwio::gui::sticker_template_apply
