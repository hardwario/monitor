#include "hwio/sticker/formats/config_file.h"

#include "format_util.h"
#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/config_json.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/formats/lrw_keys.h"
#include "hwio/sticker/proto/messages.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>
#include <QTimeZone>
#include <QtCore/qnamespace.h>
#include <QtTranslation>
#include <QtTypes>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker::formats {

namespace {

constexpr std::string_view bom = "\xEF\xBB\xBF";

std::optional<proto::ConfigGroup> sectionGroup(ExportSection section) {
    switch (section) {
    case ExportSection::Lorawan:
        return proto::ConfigGroup::Lorawan;
    case ExportSection::Application:
        return proto::ConfigGroup::Application;
    case ExportSection::Sensors:
        return proto::ConfigGroup::Sensors;
    case ExportSection::Alarms:
        return proto::ConfigGroup::Alarms;
    }
    return std::nullopt;
}

bool groupIncluded(proto::ConfigGroup group, const std::set<ExportSection>& sections) {
    return std::ranges::none_of(allExportSections(),
                                [&](ExportSection s) { return sectionGroup(s) == group; }) ||
           std::ranges::any_of(sections, [&](ExportSection s) { return sectionGroup(s) == group; });
}

std::unexpected<Error> invalid(const QString& message) {
    return std::unexpected(detail::invalidArgument(message));
}

std::optional<std::uint32_t> jsonSerial(const QJsonValue& value) {
    if (value.isDouble()) {
        const double d = value.toDouble();
        if (d >= 0 && d <= 4294967295.0 && std::floor(d) == d) {
            return static_cast<std::uint32_t>(d);
        }
    } else if (value.isString()) {
        bool ok = false;
        const qulonglong v = value.toString().trimmed().toULongLong(&ok);
        if (ok && v <= 0xFFFFFFFFULL) {
            return static_cast<std::uint32_t>(v);
        }
    }
    return std::nullopt;
}

Result<ImportedConfig> importConfig(const QJsonObject& raw) {
    ImportedConfig out;
    const QJsonObject migrated = migrateConfigJson(raw, out.notes);
    auto config = configFromProto3Json(migrated, out.notes);
    if (!config) {
        return std::unexpected(std::move(config.error()));
    }
    if (config->empty()) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The file contains no STICKER settings."));
    }
    out.config = std::move(*config);
    return out;
}

Result<ConfigFile> importDevices(const QJsonArray& list) {
    if (list.isEmpty()) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The file contains no configurations."));
    }
    if (std::cmp_greater(list.size(), maxConfigFileDevices)) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The file has more than %1 devices.")
                .arg(maxConfigFileDevices));
    }
    ConfigFile file;
    for (qsizetype i = 0; i < list.size(); ++i) {
        const QJsonValue item = list.at(i);
        if (!item.isObject() || !item.toObject().value(QStringLiteral("config")).isObject()) {
            return invalid(QCoreApplication::translate(
                "hwio::sticker",
                "The file is a list of saved STICKERs, not a configuration file."));
        }
        const QJsonObject object = item.toObject();
        auto device = importConfig(object.value(QStringLiteral("config")).toObject());
        if (!device) {
            setText(device.error(), ErrorText::Message, "hwio::sticker",
                    QT_TRANSLATE_NOOP("hwio::sticker", "Device %1: %2"),
                    {i + 1, textOf(device.error(), ErrorText::Message)});
            return std::unexpected(std::move(device.error()));
        }
        device->serial = jsonSerial(object.value(QStringLiteral("serial")));
        if (const QJsonValue name = object.value(QStringLiteral("name")); name.isString()) {
            device->name = name.toString().toStdString();
        }
        file.devices.push_back(std::move(*device));
    }
    file.batch = file.devices.size() > 1;
    return file;
}

// One config CSV row as proto3 JSON (bytes cells: upper-case hex -> base64).
Result<QJsonObject> csvRowToJson(const std::vector<std::string>& header,
                                 const std::vector<std::string>& fields,
                                 std::optional<std::size_t> colAlarms) {
    QJsonObject raw;
    for (std::size_t col = 0; col < header.size() && col < fields.size(); ++col) {
        const QString value = QString::fromStdString(fields[col]).trimmed();
        if (value.isEmpty()) {
            continue;
        }
        const std::string& name = header[col];
        if (col == colAlarms) {
            const QJsonDocument alarms = QJsonDocument::fromJson(value.toUtf8());
            if (!alarms.isObject()) {
                return invalid(QCoreApplication::translate(
                    "hwio::sticker", "the alarms column is not a JSON object."));
            }
            raw.insert(QStringLiteral("alarms"), alarms.object());
            continue;
        }
        const auto dot = name.find('.');
        if (dot == std::string::npos) {
            continue; // serial, name, firmware, build, config_version
        }
        const std::string groupName = name.substr(0, dot);
        const std::string fieldName = name.substr(dot + 1);
        QJsonValue jsonValue = value;
        const auto group = proto::configGroupFromName(groupName);
        const Setting* setting = group ? findSettingByJsonName(*group, fieldName) : nullptr;
        if (setting != nullptr) {
            if (Status notHidden = refuseHiddenKey(*setting, value.toStdString()); !notHidden) {
                return std::unexpected(std::move(notHidden).error());
            }
        }
        if (setting != nullptr && setting->type == SettingType::Bytes) {
            const auto bytes = detail::fromHex(value.toStdString());
            if (!bytes) {
                return invalid(
                    QCoreApplication::translate("hwio::sticker", "%1 is not hexadecimal.")
                        .arg(QString::fromStdString(name)));
            }
            jsonValue = QString::fromStdString(detail::toBase64(*bytes));
        }
        QJsonObject groupObject = raw.value(QString::fromStdString(groupName)).toObject();
        groupObject.insert(QString::fromStdString(fieldName), jsonValue);
        raw.insert(QString::fromStdString(groupName), groupObject);
    }
    return raw;
}

std::string stamp(std::chrono::system_clock::time_point time) {
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(time.time_since_epoch()).count();
    return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC)
        .toString(QStringLiteral("yyyyMMdd-HHmm"))
        .toStdString();
}

} // namespace

std::set<ExportSection> allExportSections() {
    return {ExportSection::Lorawan, ExportSection::Application, ExportSection::Sensors,
            ExportSection::Alarms};
}

std::string buildConfigExportJson(std::span<const DeviceConfig> devices,
                                  std::string_view exportedAtIso,
                                  const std::set<ExportSection>& sections, ExportKeys keys) {
    if (sections == std::set<ExportSection>{ExportSection::Lorawan}) {
        QJsonArray maps;
        for (const DeviceConfig& device : devices) {
            LorawanEntry entry{.serial = device.serial, .lorawan = {}};
            if (const auto it = device.config.groups.find(proto::ConfigGroup::Lorawan);
                it != device.config.groups.end()) {
                entry.lorawan = it->second;
            }
            maps.append(lorawanKeysMap(entry));
        }
        return toPrettyJson(maps.size() == 1 ? maps.at(0) : QJsonValue(maps));
    }
    QJsonArray list;
    for (const DeviceConfig& device : devices) {
        proto::ConfigValues config;
        for (const auto& [group, fields] : device.config.groups) {
            if (groupIncluded(group, sections)) {
                config.groups.emplace(group, fields);
            }
        }
        QJsonObject object;
        object.insert(QStringLiteral("serial"), static_cast<double>(device.serial));
        if (device.name) {
            object.insert(QStringLiteral("name"), QString::fromStdString(device.name.value_or("")));
        }
        if (device.firmware) {
            object.insert(QStringLiteral("firmware"),
                          QString::fromStdString(device.firmware.value_or("")));
        }
        if (device.build) {
            object.insert(QStringLiteral("build"),
                          QString::fromStdString(device.build.value_or("")));
        }
        if (device.configVersion) {
            object.insert(QStringLiteral("config_version"),
                          static_cast<double>(device.configVersion.value_or(0)));
        }
        object.insert(
            QStringLiteral("config"),
            configToProto3Json(config,
                               JsonExportOptions{.withoutSecrets = keys == ExportKeys::Without}));
        list.append(object);
    }
    QJsonObject root;
    root.insert(QStringLiteral("format"),
                QString::fromLatin1(configExportFormat.data(),
                                    static_cast<qsizetype>(configExportFormat.size())));
    root.insert(QStringLiteral("schema"), configExportSchema);
    root.insert(
        QStringLiteral("exported_at"),
        QString::fromUtf8(exportedAtIso.data(), static_cast<qsizetype>(exportedAtIso.size())));
    root.insert(QStringLiteral("devices"), list);
    return toPrettyJson(root);
}

std::string buildConfigExportCsv(std::span<const DeviceConfig> devices,
                                 const std::set<ExportSection>& sections, ExportKeys keys) {
    struct Column {
        proto::ConfigGroup group;
        const Setting* setting;
    };
    std::vector<Column> columns;
    for (const proto::ConfigGroup group :
         {proto::ConfigGroup::Lorawan, proto::ConfigGroup::Application,
          proto::ConfigGroup::Sensors}) {
        if (!std::ranges::any_of(sections,
                                 [&](ExportSection s) { return sectionGroup(s) == group; })) {
            continue;
        }
        for (const Setting* setting : groupSettings(group)) {
            if (!setting->secret || keys == ExportKeys::With) {
                columns.push_back(Column{.group = group, .setting = setting});
            }
        }
    }
    const bool includeAlarms = sections.contains(ExportSection::Alarms);

    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> header{"serial", "name", "firmware", "build", "config_version"};
    for (const Column& c : columns) {
        header.push_back(std::string(proto::configGroupName(c.group)) + "." +
                         settingJsonName(*c.setting));
    }
    if (includeAlarms) {
        header.emplace_back("alarms");
    }
    rows.push_back(std::move(header));

    for (const DeviceConfig& device : devices) {
        std::vector<std::string> row{std::to_string(device.serial), device.name.value_or(""),
                                     device.firmware.value_or(""), device.build.value_or(""),
                                     device.configVersion ? std::to_string(*device.configVersion)
                                                          : std::string()};
        for (const Column& c : columns) {
            const proto::FieldValue* value = device.config.find(c.group, c.setting->field);
            row.push_back(value == nullptr ? std::string() : settingToCell(*c.setting, *value));
        }
        if (includeAlarms) {
            std::string cell;
            if (const auto it = device.config.groups.find(proto::ConfigGroup::Alarms);
                it != device.config.groups.end()) {
                proto::ConfigValues alarms;
                alarms.groups.emplace(it->first, it->second);
                const QJsonObject json = configToProto3Json(alarms);
                cell = QJsonDocument(json.value(QStringLiteral("alarms")).toObject())
                           .toJson(QJsonDocument::Compact)
                           .toStdString();
            }
            row.push_back(std::move(cell));
        }
        rows.push_back(std::move(row));
    }
    return encodeCsv(rows);
}

std::string configExportFilename(std::span<const DeviceConfig> devices,
                                 std::chrono::system_clock::time_point time,
                                 std::string_view extension) {
    if (devices.size() == 1) {
        return "sticker-" + std::to_string(devices.front().serial) + "-" + stamp(time) + "." +
               std::string(extension);
    }
    return "stickers-" + std::to_string(devices.size()) + "-" + stamp(time) + "." +
           std::string(extension);
}

Result<ConfigFile> parseConfigJson(std::string_view text) {
    if (text.starts_with(bom)) {
        text.remove_prefix(bom.size());
    }
    if (text.size() > maxConfigFileSize) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The file is larger than %1 KiB.")
                .arg(maxConfigFileSize / 1024));
    }
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(text.data(), static_cast<qsizetype>(text.size())), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The file is not valid JSON (at byte %1).")
                .arg(parseError.offset));
    }
    if (document.isArray()) {
        return importDevices(document.array());
    }
    if (!document.isObject()) {
        return invalid(QCoreApplication::translate("hwio::sticker",
                                                   "The file is not a STICKER configuration."));
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("entries")).isArray() &&
        root.contains(QStringLiteral("serial"))) {
        return invalid(QCoreApplication::translate(
            "hwio::sticker",
            "The file is a STICKER change log of the Manager app, which Monitor cannot read. "
            "Export the configuration in the Manager app instead."));
    }
    if (root.value(QStringLiteral("format")).toString().toStdString() == configExportFormat) {
        return importDevices(root.value(QStringLiteral("devices")).toArray());
    }
    const QJsonObject raw = root.value(QStringLiteral("config")).isObject()
                                ? root.value(QStringLiteral("config")).toObject()
                                : root;
    auto device = importConfig(raw);
    if (!device) {
        return std::unexpected(std::move(device.error()));
    }
    if (raw != root) {
        device->serial = jsonSerial(root.value(QStringLiteral("serial")));
        if (const QJsonValue name = root.value(QStringLiteral("name")); name.isString()) {
            device->name = name.toString().toStdString();
        }
    }
    ConfigFile file;
    file.devices.push_back(std::move(*device));
    return file;
}

Result<ConfigFile> parseConfigCsv(std::string_view text) {
    if (text.starts_with(bom)) {
        text.remove_prefix(bom.size());
    }
    auto records = decodeCsv(text, maxConfigFileDevices + 1000);
    if (!records) {
        return std::unexpected(std::move(records.error()));
    }
    std::erase_if(*records, [](const CsvRecord& r) { return isBlankRecord(r.fields); });
    if (records->empty()) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The file contains no configurations."));
    }
    const CsvRecord& header = records->front();
    const auto column = [&](std::string_view name) -> std::optional<std::size_t> {
        const auto it = std::ranges::find(header.fields, name);
        if (it == header.fields.end()) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(it - header.fields.begin());
    };
    const auto colSerial = column("serial");
    if (!colSerial) {
        return invalid(QCoreApplication::translate("hwio::sticker",
                                                   "Line %1: the header has no \"serial\" column.")
                           .arg(header.line));
    }
    const auto colName = column("name");
    const auto colAlarms = column("alarms");
    if (records->size() - 1 > maxConfigFileDevices) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The file has more than %1 devices.")
                .arg(maxConfigFileDevices));
    }

    ConfigFile file;
    for (std::size_t r = 1; r < records->size(); ++r) {
        const CsvRecord& record = (*records)[r];
        const auto lineError = [&](const QString& message) {
            return invalid(QCoreApplication::translate("hwio::sticker", "Line %1: %2")
                               .arg(record.line)
                               .arg(message));
        };
        const auto cell = [&](std::size_t col) -> QString {
            return col < record.fields.size() ? QString::fromStdString(record.fields[col]).trimmed()
                                              : QString();
        };
        auto raw = csvRowToJson(header.fields, record.fields, colAlarms);
        if (!raw) {
            return lineError(QString::fromStdString(raw.error().message));
        }
        auto device = importConfig(*raw);
        if (!device) {
            return lineError(QString::fromStdString(device.error().message));
        }
        device->serial = jsonSerial(cell(*colSerial));
        if (colName && !cell(*colName).isEmpty()) {
            device->name = cell(*colName).toStdString();
        }
        file.devices.push_back(std::move(*device));
    }
    file.batch = file.devices.size() > 1;
    return file;
}

Result<ConfigFile> readConfigFile(const std::filesystem::path& path) {
    auto text = detail::readBoundedFile(path, maxConfigFileSize);
    if (!text) {
        return std::unexpected(std::move(text.error()));
    }
    const bool csv =
        detail::toQString(path.extension()).compare(QStringLiteral(".csv"), Qt::CaseInsensitive) ==
        0;
    auto file = csv ? parseConfigCsv(*text) : parseConfigJson(*text);
    if (!file) {
        file.error().detail = detail::toQString(path).toStdString();
    }
    return file;
}

} // namespace hwio::sticker::formats
