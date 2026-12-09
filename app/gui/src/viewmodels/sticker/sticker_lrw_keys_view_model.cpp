#include "viewmodels/sticker/sticker_lrw_keys_view_model.h"

#include "gui_log.h"
#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/lrw_keys.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker/sticker_files.h"
#include "viewmodels/sticker/sticker_template_apply.h"
#include "viewmodels/sticker_config_texts.h"
#include "viewmodels/sticker_tab_view_model.h"

#include <QLatin1String>
#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::gui {

namespace {

namespace formats = sticker::formats;
namespace files = sticker_files;
using sticker::proto::ConfigGroup;

// The LoRaWAN keys and identifiers (as `hwio sticker lrw-keys`): DevEUI .. AppSKey, activation.
constexpr std::array<std::uint32_t, 8> keyFields{6U, 7U, 8U, 9U, 10U, 11U, 12U, 5U};
constexpr const char* mask = "••••••••••••••••";

void wipeValue(sticker::proto::FieldValue& value) {
    if (auto* bytes = std::get_if<sticker::proto::Bytes>(&value)) {
        std::ranges::fill(*bytes, std::byte{0});
    }
}

} // namespace

StickerLrwKeysViewModel::StickerLrwKeysViewModel(
    DeviceTabViewModel* tab, std::function<void(const QString&, const QString&)> copy,
    QObject* parent)
    : QObject(parent), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr),
      m_copy(std::move(copy)) {
    if (!m_sticker.isNull()) {
        connect(m_sticker, &StickerTabViewModel::changed, this, &StickerLrwKeysViewModel::changed);
    }
}

StickerLrwKeysViewModel::~StickerLrwKeysViewModel() { wipe(); }

bool StickerLrwKeysViewModel::canRead() const {
    return !m_reading && !m_sticker.isNull() && m_sticker->canRun();
}

QVariantList StickerLrwKeysViewModel::devices() const {
    QVariantList list;
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        const formats::LorawanEntry& entry = m_entries.at(i);
        const QString serial = QString::number(entry.serial);
        QVariantList fields;
        for (const std::uint32_t field : keyFields) {
            const sticker::Setting* setting = sticker::findSetting(ConfigGroup::Lorawan, field);
            const auto it = entry.lorawan.find(field);
            if (setting == nullptr || it == entry.lorawan.end()) {
                continue;
            }
            const QString key = QString::fromStdString(sticker::settingKey(*setting));
            const bool revealed = !setting->secret || m_revealed.contains(serial.toStdString() +
                                                                          "/" + key.toStdString());
            fields.append(
                QVariantMap{{QStringLiteral("key"), key},
                            {QStringLiteral("label"), sticker_config_texts::settingLabel(*setting)},
                            // A masked key never leaves C++ as text.
                            {QStringLiteral("value"),
                             revealed ? sticker_template_apply::valueText(*setting, &it->second)
                                      : QString::fromUtf8(mask)},
                            {QStringLiteral("secret"), setting->secret},
                            {QStringLiteral("revealed"), revealed}});
        }
        list.append(QVariantMap{{QStringLiteral("serial"), serial},
                                {QStringLiteral("name"), m_names.at(i)},
                                {QStringLiteral("fields"), fields}});
    }
    return list;
}

void StickerLrwKeysViewModel::read() {
    if (!canRead()) {
        return;
    }
    const std::optional<std::uint32_t> serial = m_sticker->serial();
    const QString name = m_sticker->name();
    const QPointer<StickerLrwKeysViewModel> self(this);
    const bool submitted = m_sticker->submit<sticker::proto::ConfigValues>(
        QStringLiteral("lrw-keys"),
        [](sticker::StickerClient& client) -> Result<sticker::proto::ConfigValues> {
            sticker::proto::GetParam selection;
            for (const std::uint32_t field : keyFields) {
                selection.fields[ConfigGroup::Lorawan].push_back(field);
            }
            return client.param(selection);
        },
        [this, self, serial, name](Result<sticker::proto::ConfigValues> values) {
            if (!self) {
                return;
            }
            m_reading = false;
            if (!values || !serial) {
                m_error = values ? ErrorInfo() : ErrorInfo(values.error());
                emit changed();
                return;
            }
            formats::LorawanEntry entry{.serial = *serial, .lorawan = {}};
            if (const auto group = values->groups.find(ConfigGroup::Lorawan);
                group != values->groups.end()) {
                entry.lorawan = std::move(group->second);
            }
            for (auto& [field, value] : values->groups[ConfigGroup::Lorawan]) {
                wipeValue(value);
            }
            const auto it = std::ranges::find(m_entries, *serial, &formats::LorawanEntry::serial);
            if (it != m_entries.end()) { // a new read replaces the entry
                const auto index = static_cast<std::size_t>(it - m_entries.begin());
                for (auto& [field, value] : it->lorawan) {
                    wipeValue(value);
                }
                m_entries.erase(it);
                m_names.erase(m_names.begin() + static_cast<std::ptrdiff_t>(index));
            } else if (full()) {
                m_status =
                    tr("The list is full (%1 STICKERs). Export it and clear it to read more.")
                        .arg(maxDevices);
                for (auto& [field, value] : entry.lorawan) {
                    wipeValue(value);
                }
                emit changed();
                return;
            }
            m_entries.insert(m_entries.begin(), std::move(entry));
            m_names.insert(m_names.begin(), name);
            qCInfo(lcGui) << "STICKER LoRaWAN keys: read; entries" << m_entries.size();
            m_error = ErrorInfo();
            m_status = tr("Keys read. STICKERs in the list: %1").arg(m_entries.size());
            emit changed();
        });
    if (submitted) {
        m_reading = true;
        m_status = tr("Reading the LoRaWAN keys…");
        emit changed();
    }
}

void StickerLrwKeysViewModel::reveal(const QString& serial, const QString& key, bool shown) {
    const std::string id = serial.toStdString() + "/" + key.toStdString();
    if (shown) {
        m_revealed.insert(id);
    } else {
        m_revealed.erase(id);
    }
    emit changed();
}

std::string StickerLrwKeysViewModel::text() const {
    std::string out;
    for (const formats::LorawanEntry& entry : m_entries) {
        if (!out.empty()) {
            out += "\n\n";
        }
        out += formats::lorawanKeysText(entry);
    }
    return out;
}

QString StickerLrwKeysViewModel::exportFileName() const {
    return m_entries.size() == 1
               ? QStringLiteral("sticker-%1-lorawan-keys.json").arg(m_entries.front().serial)
               : QStringLiteral("stickers-%1-lorawan-keys.json").arg(m_entries.size());
}

bool StickerLrwKeysViewModel::exportFile(const QUrl& url) {
    if (m_entries.empty()) {
        return false;
    }
    const QString path = files::localPath(url);
    std::string content;
    if (path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive)) {
        content = formats::buildLorawanKeysCsv(m_entries);
    } else if (path.endsWith(QLatin1String(".txt"), Qt::CaseInsensitive)) {
        content = text() + "\n";
    } else {
        content = formats::buildLorawanKeysJson(m_entries);
    }
    const Status written = files::writeTextFile(path, content);
    std::ranges::fill(content, '\0');
    if (!written) {
        m_error = ErrorInfo(written.error());
        emit changed();
        return false;
    }
    qCInfo(lcGui) << "STICKER LoRaWAN keys: exported" << m_entries.size() << "entries";
    m_status = tr("The keys are written to %1. Keep the file safe.").arg(files::fileName(path));
    emit changed();
    return true;
}

void StickerLrwKeysViewModel::copyAll() {
    if (m_entries.empty() || !m_copy) {
        return;
    }
    std::string content = text();
    m_copy(QString::fromStdString(content), tr("The LoRaWAN keys are copied."));
    std::ranges::fill(content, '\0');
}

void StickerLrwKeysViewModel::wipe() {
    for (formats::LorawanEntry& entry : m_entries) {
        for (auto& [field, value] : entry.lorawan) {
            wipeValue(value);
        }
    }
    m_entries.clear();
    m_names.clear();
    m_revealed.clear();
}

void StickerLrwKeysViewModel::clearList() {
    wipe();
    m_status.clear();
    emit changed();
}

void StickerLrwKeysViewModel::dismissError() {
    m_error = ErrorInfo();
    emit changed();
}

void StickerLrwKeysViewModel::retranslate() { emit changed(); }

} // namespace hwio::gui
