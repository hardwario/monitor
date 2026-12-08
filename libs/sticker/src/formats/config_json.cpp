#include "hwio/sticker/formats/config_json.h"

#include "format_util.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLatin1Char>
#include <QString>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::sticker::formats {

namespace {

constexpr std::array allGroups{proto::ConfigGroup::Lorawan, proto::ConfigGroup::Application,
                               proto::ConfigGroup::Sensors, proto::ConfigGroup::Alarms,
                               proto::ConfigGroup::P2p};

QString qs(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

Error badValue(const Setting& setting) {
    return detail::invalidArgument(
        QCoreApplication::translate("hwio::sticker", "Invalid value for %1 in the file.")
            .arg(qs(settingKey(setting))),
        settingKey(setting));
}

std::optional<std::uint32_t> jsonUint(const QJsonValue& value) {
    if (!value.isDouble()) {
        return std::nullopt;
    }
    const double d = value.toDouble();
    if (d < 0 || d > 4294967295.0 || std::floor(d) != d) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(d);
}

// Normalises history_channels and checks the value against the schema. nullopt = leave it out.
Result<std::optional<proto::FieldValue>> finish(const Setting& setting, proto::FieldValue value) {
    if (setting.group == proto::ConfigGroup::Application && setting.name == "history_channels") {
        if (const auto* bytes = std::get_if<proto::Bytes>(&value)) {
            auto normalized = normalizeHistoryChannels(*bytes);
            if (!normalized) {
                return std::optional<proto::FieldValue>{};
            }
            value = std::move(*normalized);
        }
    }
    if (auto ok = validateSettingValue(setting, value); !ok) {
        return std::unexpected(std::move(ok.error()));
    }
    return std::optional<proto::FieldValue>{std::move(value)};
}

Result<proto::FieldValue> valueFromJson(const Setting& setting, const QJsonValue& value) {
    if (value.isString()) {
        const std::string text = value.toString().toStdString();
        if (Status notHidden = refuseHiddenKey(setting, text); !notHidden) {
            return std::unexpected(std::move(notHidden).error());
        }
        if (setting.type == SettingType::Bytes) {
            auto bytes = detail::fromBase64(text);
            if (!bytes) {
                return std::unexpected(badValue(setting));
            }
            return proto::FieldValue{std::move(*bytes)};
        }
        // Enum names, numbers written as strings (proto3 JSON allows them), true / false.
        return parseSettingValue(setting, text);
    }
    switch (setting.type) {
    case SettingType::Bool:
        if (value.isBool()) {
            return proto::FieldValue{value.toBool()};
        }
        break;
    case SettingType::Uint:
    case SettingType::Enum:
        if (auto v = jsonUint(value)) {
            return proto::FieldValue{*v};
        }
        break;
    case SettingType::Bytes:
        break;
    }
    return std::unexpected(badValue(setting));
}

int keyRank(const QString& key) {
    static constexpr std::array<std::string_view, 28> order{
        "serial",         "SN",
        "format",         "name",
        "payload_b64",    "created_at",
        "source_serial",  "schema",
        "exported_at",    "migration_notes",
        "firmware",       "build",
        "config_version", "devices",
        "config",         "Activation",
        "DevEUI",         "JoinEUI",
        "AppKey",         "NwkKey",
        "DevAddr",        "NwkSKey",
        "AppSKey",        "lorawan",
        "application",    "sensors",
        "alarms",         "p2p",
    };
    const std::string text = key.toStdString();
    // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
    if (const auto it = std::ranges::find(order, text); it != order.end()) {
        return static_cast<int>(std::distance(order.begin(), it));
    }
    // Config fields ("subBand", "lorawan.subBand") by field number.
    QString name = key;
    if (const auto dot = name.indexOf(QLatin1Char('.')); dot >= 0) {
        name = name.mid(dot + 1);
    }
    for (const proto::ConfigGroup group : allGroups) {
        if (const Setting* s = findSettingByJsonName(group, name.toStdString())) {
            return 1000 + static_cast<int>(s->field);
        }
    }
    return 100000;
}

std::string jsonString(const QString& text) {
    const QByteArray encoded = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
    return encoded.mid(1, encoded.size() - 2).toStdString();
}

void writePretty(const QJsonValue& value, int indent, std::string& out);

void writeObject(const QJsonObject& object, int indent, std::string& out) {
    if (object.isEmpty()) {
        out += "{}";
        return;
    }
    auto keys = object.keys();
    std::ranges::stable_sort(keys, [](const QString& a, const QString& b) {
        const int ra = keyRank(a);
        const int rb = keyRank(b);
        return ra != rb ? ra < rb : a < b;
    });
    const std::string innerPad(static_cast<std::size_t>(indent + 1) * 2, ' ');
    out += "{\n";
    for (qsizetype i = 0; i < keys.size(); ++i) {
        out += innerPad;
        out += jsonString(keys[i]);
        out += ": ";
        writePretty(object.value(keys[i]), indent + 1, out);
        out += i + 1 < keys.size() ? ",\n" : "\n";
    }
    out += std::string(static_cast<std::size_t>(indent) * 2, ' ');
    out += "}";
}

void writeArray(const QJsonArray& array, int indent, std::string& out) {
    if (array.isEmpty()) {
        out += "[]";
        return;
    }
    const std::string innerPad(static_cast<std::size_t>(indent + 1) * 2, ' ');
    out += "[\n";
    for (qsizetype i = 0; i < array.size(); ++i) {
        out += innerPad;
        writePretty(array.at(i), indent + 1, out);
        out += i + 1 < array.size() ? ",\n" : "\n";
    }
    out += std::string(static_cast<std::size_t>(indent) * 2, ' ');
    out += "]";
}

void writePretty(const QJsonValue& value, int indent, std::string& out) {
    if (value.isObject()) {
        writeObject(value.toObject(), indent, out);
    } else if (value.isArray()) {
        writeArray(value.toArray(), indent, out);
    } else if (value.isString()) {
        out += jsonString(value.toString());
    } else if (value.isBool()) {
        out += value.toBool() ? "true" : "false";
    } else if (value.isDouble()) {
        const double d = value.toDouble();
        out += (std::floor(d) == d && std::fabs(d) < 9.0e15)
                   ? std::to_string(static_cast<std::int64_t>(d))
                   : std::format("{}", d);
    } else {
        out += "null";
    }
}

std::optional<proto::ConfigGroup> groupOfField(std::uint32_t number) {
    // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
    const auto group = std::ranges::find_if(
        allGroups, [&](proto::ConfigGroup g) { return appConfigField(g) == number; });
    if (group == allGroups.end()) {
        return std::nullopt;
    }
    return *group;
}

Result<proto::FieldValue> decodeWireValue(const Setting& setting, const proto::Field& f) {
    const bool bytesType = setting.type == SettingType::Bytes;
    if (bytesType) {
        if (f.type != proto::WireType::LengthDelimited) {
            return std::unexpected(badValue(setting));
        }
        return proto::FieldValue{f.copy()};
    }
    if (f.type != proto::WireType::Varint) {
        return std::unexpected(badValue(setting));
    }
    if (setting.type == SettingType::Bool) {
        return proto::FieldValue{f.boolean()};
    }
    if (f.varint > 0xFFFFFFFFULL) {
        return std::unexpected(badValue(setting));
    }
    return proto::FieldValue{f.u32()};
}

Error notAConfiguration() {
    return detail::invalidArgument(
        QCoreApplication::translate("hwio::sticker", "The data is not a STICKER configuration."));
}

Status decodeGroup(proto::ConfigGroup group, std::span<const std::byte> data,
                   proto::ConfigValues& config, std::vector<ConfigNote>& notes) {
    proto::Reader reader(data);
    while (true) {
        auto sub = reader.next();
        if (!sub) {
            return std::unexpected(notAConfiguration());
        }
        if (!*sub) {
            return {};
        }
        const proto::Field& f = **sub;
        const Setting* setting = findSetting(group, f.number);
        if (setting == nullptr) {
            addConfigNote(
                notes, {.kind = ConfigNoteKind::UnknownFieldIgnored,
                        .field = std::format("{}.#{}", proto::configGroupName(group), f.number)});
            continue;
        }
        auto value = decodeWireValue(*setting, f);
        if (!value) {
            return std::unexpected(std::move(value.error()));
        }
        auto checked = finish(*setting, std::move(*value));
        if (!checked) {
            return std::unexpected(std::move(checked.error()));
        }
        if (*checked) {
            config.set(group, setting->field, std::move(**checked));
        }
    }
}

} // namespace

std::uint32_t appConfigField(proto::ConfigGroup group) noexcept {
    switch (group) {
    case proto::ConfigGroup::Lorawan:
        return 5;
    case proto::ConfigGroup::Application:
        return 6;
    case proto::ConfigGroup::Sensors:
        return 7;
    case proto::ConfigGroup::Alarms:
        return 8;
    case proto::ConfigGroup::P2p:
        return 11;
    }
    return 0;
}

std::string settingJsonName(const Setting& setting) { return detail::jsonName(setting.protoName); }

const Setting* findSettingByJsonName(proto::ConfigGroup group, std::string_view name) noexcept {
    for (const Setting& setting : settings()) {
        if (!setting.onWire || setting.group != group) {
            continue;
        }
        if (setting.protoName == name || detail::jsonName(setting.protoName) == name) {
            return &setting;
        }
    }
    return nullptr;
}

std::vector<const Setting*> groupSettings(proto::ConfigGroup group) {
    std::vector<const Setting*> out;
    for (const Setting& setting : settings()) {
        if (setting.onWire && setting.group == group) {
            out.push_back(&setting);
        }
    }
    std::ranges::sort(out, {}, &Setting::field);
    return out;
}

QJsonValue settingToJson(const Setting& setting, const proto::FieldValue& value) {
    if (const auto* b = std::get_if<bool>(&value)) {
        return *b;
    }
    if (const auto* v = std::get_if<std::uint32_t>(&value)) {
        if (setting.type == SettingType::Enum) {
            const auto it = std::ranges::find(setting.enumValues, *v, &EnumValue::value);
            if (it != setting.enumValues.end()) {
                return qs(it->name);
            }
        }
        return static_cast<double>(*v);
    }
    return QString::fromStdString(detail::toBase64(std::get<proto::Bytes>(value)));
}

std::string settingToCell(const Setting& setting, const proto::FieldValue& value) {
    if (const auto* b = std::get_if<bool>(&value)) {
        return *b ? "true" : "false";
    }
    if (const auto* v = std::get_if<std::uint32_t>(&value)) {
        if (setting.type == SettingType::Enum) {
            const auto it = std::ranges::find(setting.enumValues, *v, &EnumValue::value);
            if (it != setting.enumValues.end()) {
                return std::string(it->name);
            }
        }
        return std::to_string(*v);
    }
    return detail::toHexUpper(std::get<proto::Bytes>(value));
}

QJsonObject configToProto3Json(const proto::ConfigValues& config, JsonExportOptions options) {
    QJsonObject root;
    for (const auto& [group, fields] : config.groups) {
        QJsonObject object;
        for (const auto& [field, value] : fields) {
            const Setting* setting = findSetting(group, field);
            if (setting == nullptr || (options.withoutSecrets && setting->secret)) {
                continue;
            }
            object.insert(QString::fromStdString(settingJsonName(*setting)),
                          settingToJson(*setting, value));
        }
        if (!object.isEmpty()) {
            root.insert(qs(proto::configGroupName(group)), object);
        }
    }
    return root;
}

Result<proto::ConfigValues> configFromProto3Json(const QJsonObject& json,
                                                 std::vector<ConfigNote>& notes) {
    proto::ConfigValues config;
    for (auto it = json.begin(); it != json.end(); ++it) {
        const std::string key = it.key().toStdString();
        const auto group = proto::configGroupFromName(key);
        if (!group || !it.value().isObject()) {
            addConfigNote(notes, {.kind = ConfigNoteKind::UnknownFieldIgnored, .field = key});
            continue;
        }
        const QJsonObject fields = it.value().toObject();
        for (auto f = fields.begin(); f != fields.end(); ++f) {
            const std::string name = f.key().toStdString();
            const Setting* setting = findSettingByJsonName(*group, name);
            if (setting == nullptr) {
                addConfigNote(notes, {.kind = ConfigNoteKind::UnknownFieldIgnored,
                                      .field = std::format("{}.{}", key, name)});
                continue;
            }
            auto value = valueFromJson(*setting, f.value());
            if (!value) {
                return std::unexpected(std::move(value.error()));
            }
            auto checked = finish(*setting, std::move(*value));
            if (!checked) {
                return std::unexpected(std::move(checked.error()));
            }
            if (*checked) {
                config.set(*group, setting->field, std::move(**checked));
            }
        }
    }
    return config;
}

proto::Bytes encodeAppConfig(const proto::ConfigValues& config) {
    proto::Writer writer;
    for (const auto& [group, fields] : config.groups) {
        if (fields.empty()) {
            continue;
        }
        writer.bytes(appConfigField(group), proto::encodeGroup(group, fields));
    }
    return writer.take();
}

Result<proto::ConfigValues> decodeAppConfig(std::span<const std::byte> payload,
                                            std::vector<ConfigNote>& notes) {
    proto::ConfigValues config;
    proto::Reader root(payload);
    while (true) {
        auto field = root.next();
        if (!field) {
            return std::unexpected(notAConfiguration());
        }
        if (!*field) {
            return config;
        }
        const proto::Field& f = **field;
        const auto group = groupOfField(f.number);
        if (!group || f.type != proto::WireType::LengthDelimited) {
            addConfigNote(notes, {.kind = ConfigNoteKind::UnknownFieldIgnored,
                                  .field = std::format("#{}", f.number)});
            continue;
        }
        if (auto ok = decodeGroup(*group, f.bytes, config, notes); !ok) {
            return std::unexpected(std::move(ok.error()));
        }
    }
}

std::string toPrettyJson(const QJsonValue& value) {
    std::string out;
    writePretty(value, 0, out);
    return out;
}

} // namespace hwio::sticker::formats
