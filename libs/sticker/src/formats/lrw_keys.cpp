#include "hwio/sticker/formats/lrw_keys.h"

#include "format_util.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/config_json.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::sticker::formats {

namespace {

// Display name and lorawan field number of the keys, in the Manager's order.
constexpr std::array<std::pair<std::string_view, std::uint32_t>, 7> keyFields{{
    {"DevEUI", 6},
    {"JoinEUI", 7},
    {"AppKey", 9},
    {"NwkKey", 8},
    {"DevAddr", 10},
    {"NwkSKey", 11},
    {"AppSKey", 12},
}};
constexpr std::uint32_t activationField = 5;

QJsonObject rowObject(const LorawanEntry& entry) {
    QJsonObject row;
    row.insert(QStringLiteral("serial"), static_cast<double>(entry.serial));
    for (const Setting* setting : groupSettings(proto::ConfigGroup::Lorawan)) {
        const auto it = entry.lorawan.find(setting->field);
        if (it != entry.lorawan.end()) {
            row.insert(QString::fromStdString("lorawan." + settingJsonName(*setting)),
                       QString::fromStdString(settingToCell(*setting, it->second)));
        }
    }
    return row;
}

} // namespace

std::string buildLorawanKeysCsv(std::span<const LorawanEntry> entries) {
    const auto fields = groupSettings(proto::ConfigGroup::Lorawan);
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> header{"serial"};
    for (const Setting* setting : fields) {
        header.push_back("lorawan." + settingJsonName(*setting));
    }
    rows.push_back(std::move(header));
    for (const LorawanEntry& entry : entries) {
        std::vector<std::string> row{std::to_string(entry.serial)};
        for (const Setting* setting : fields) {
            const auto it = entry.lorawan.find(setting->field);
            row.push_back(it == entry.lorawan.end() ? std::string()
                                                    : settingToCell(*setting, it->second));
        }
        rows.push_back(std::move(row));
    }
    return encodeCsv(rows);
}

std::string buildLorawanKeysJson(std::span<const LorawanEntry> entries) {
    if (entries.size() == 1) {
        return toPrettyJson(rowObject(entries.front()));
    }
    QJsonArray array;
    for (const LorawanEntry& entry : entries) {
        array.append(rowObject(entry));
    }
    return toPrettyJson(array);
}

QJsonObject lorawanKeysMap(const LorawanEntry& entry) {
    QJsonObject out;
    out.insert(QStringLiteral("SN"), static_cast<double>(entry.serial));
    if (const auto it = entry.lorawan.find(activationField); it != entry.lorawan.end()) {
        if (const Setting* setting = findSetting(proto::ConfigGroup::Lorawan, activationField)) {
            out.insert(QStringLiteral("Activation"),
                       QString::fromStdString(settingToCell(*setting, it->second)));
        }
    }
    for (const auto& [name, field] : keyFields) {
        const auto it = entry.lorawan.find(field);
        if (it == entry.lorawan.end()) {
            continue;
        }
        const auto* bytes = std::get_if<proto::Bytes>(&it->second);
        if (bytes != nullptr && !bytes->empty()) {
            out.insert(QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size())),
                       QString::fromStdString(detail::toHexUpper(*bytes)));
        }
    }
    return out;
}

std::string lorawanKeysText(const LorawanEntry& entry) {
    const QJsonObject map = lorawanKeysMap(entry);
    std::string text = "SN: " + std::to_string(entry.serial);
    if (map.contains(QStringLiteral("Activation"))) {
        text += "\nActivation: " + map.value(QStringLiteral("Activation")).toString().toStdString();
    }
    for (const auto& [name, field] : keyFields) {
        const QString key = QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
        if (map.contains(key)) {
            text += "\n" + std::string(name) + ": " + map.value(key).toString().toStdString();
        }
    }
    return text;
}

} // namespace hwio::sticker::formats
