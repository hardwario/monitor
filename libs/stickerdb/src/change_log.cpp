#include "change_log.h"

#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/proto/messages.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>
#include <QtTypes>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::stickerdb::changelog {

namespace {

bool loggable(const sticker::Setting* setting) {
    return setting != nullptr && setting->group.has_value() && setting->onWire && !setting->secret;
}

} // namespace

Settings fromConfig(const sticker::proto::ConfigValues& config) {
    Settings out;
    for (const auto& [group, fields] : config.groups) {
        for (const auto& [field, value] : fields) {
            const sticker::Setting* setting = sticker::findSetting(group, field);
            if (!loggable(setting)) {
                continue;
            }
            out.emplace(sticker::settingKey(*setting),
                        sticker::formatSettingValue(*setting, value));
        }
    }
    return out;
}

Settings scrub(Settings settings) {
    std::erase_if(settings, [](const auto& entry) {
        return !loggable(sticker::findSetting(entry.first)) || !entry.first.contains('.');
    });
    return settings;
}

std::string toJson(const Settings& settings) {
    QJsonObject object;
    for (const auto& [key, value] : settings) {
        object.insert(QString::fromStdString(key), QString::fromStdString(value));
    }
    return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
}

std::optional<Settings> fromJson(std::string_view json) {
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(json.data(), static_cast<qsizetype>(json.size())), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return std::nullopt;
    }
    Settings out;
    const QJsonObject object = document.object();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!it.value().isString()) {
            return std::nullopt;
        }
        out.emplace(it.key().toStdString(), it.value().toString().toStdString());
    }
    return out;
}

Settings accumulate(std::span<const std::string> changesJsons) {
    Settings out;
    for (const std::string& json : changesJsons) {
        if (auto entry = fromJson(json)) {
            for (auto& [key, value] : *entry) {
                out.insert_or_assign(key, std::move(value));
            }
        }
    }
    return out;
}

Settings changed(const Settings& current, const Settings& next) {
    Settings out;
    for (const auto& [key, value] : next) {
        const auto it = current.find(key);
        if (it == current.end() || it->second != value) {
            out.emplace(key, value);
        }
    }
    return out;
}

} // namespace hwio::stickerdb::changelog
