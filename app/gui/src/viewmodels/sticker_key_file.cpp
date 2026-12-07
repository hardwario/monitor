#include "viewmodels/sticker_key_file.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"
#include "settings_store.h"
#include "viewmodels/error_info.h"

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QtContainerFwd>
#include <QtTypes>

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <utility>

namespace hwio::gui {

namespace {

const QString keysFileKey = QStringLiteral("sticker/keysFile");

} // namespace

StickerKeyFile::StickerKeyFile(SettingsStore* store, QObject* parent)
    : QObject(parent), m_store(store) {
    if (m_store && m_store->isRegistered(keysFileKey)) {
        m_path = m_store->value(keysFileKey).toString();
    }
    load();
}

void StickerKeyFile::registerKeys(SettingsStore& store) {
    const std::array keys{SettingKey{.path = keysFileKey,
                                     .type = QMetaType::QString,
                                     .defaultValue = QString(),
                                     .validator = validators::maxLength(maxPathChars)}};
    store.registerKeys(keys);
}

int StickerKeyFile::deviceCount() const { return m_keys ? static_cast<int>(m_keys->size()) : 0; }

QString StickerKeyFile::statusText() const {
    if (m_path.isEmpty()) {
        return tr("No key file chosen.");
    }
    if (m_error.valid()) {
        return m_error.message();
    }
    return tr("Devices in the key file: %1").arg(deviceCount());
}

QStringList StickerKeyFile::warnings() const {
    QStringList lines;
    if (!m_keys) {
        return lines;
    }
    for (const sticker::KeyStoreWarning& warning : m_keys->warnings()) {
        if (lines.size() >= maxWarnings) {
            break;
        }
        lines.append(tr("Line %1: %2")
                         .arg(static_cast<qulonglong>(warning.line))
                         .arg(toQString(warning.reason)));
    }
    return lines;
}

int StickerKeyFile::warningCount() const {
    return m_keys ? static_cast<int>(m_keys->warnings().size()) : 0;
}

bool StickerKeyFile::writePath(const QString& path) {
    if (!m_store || !m_store->isRegistered(keysFileKey) || m_store->readOnly()) {
        m_path = path; // for this run only
        return true;
    }
    if (const Status stored = m_store->setValue(keysFileKey, path); !stored) {
        qCWarning(lcGui) << "Could not store" << keysFileKey;
        return false;
    }
    m_path = path;
    return true;
}

bool StickerKeyFile::setFile(const QUrl& url) {
    if (!url.isLocalFile()) {
        m_error = ErrorInfo(nonLocalFileError(url));
        changed(); // signal
        return false;
    }
    const QString path = QDir::toNativeSeparators(url.toLocalFile());
    if (path.size() > maxPathChars || !writePath(path)) {
        return false;
    }
    load();
    return true;
}

void StickerKeyFile::clear() {
    if (m_path.isEmpty() || !writePath(QString())) {
        return;
    }
    load();
}

void StickerKeyFile::reload() { load(); }

void StickerKeyFile::load() {
    m_keys.reset();
    m_error = ErrorInfo();
    m_modified = {};
    m_size = -1;
    if (!m_path.isEmpty()) {
        const QFileInfo info(m_path);
        m_modified = info.lastModified();
        m_size = info.exists() ? info.size() : -1;
        auto store = sticker::KeyStore::load(std::filesystem::path(m_path.toStdU16String()));
        if (store) {
            m_keys.emplace(std::move(*store));
            qCInfo(lcGui) << "STICKER key file loaded:" << m_keys->size() << "devices,"
                          << m_keys->warnings().size() << "warnings";
        } else {
            qCInfo(lcGui) << "STICKER key file not loaded:" << toQString(idOf(store.error().code));
            m_error = ErrorInfo(store.error());
        }
    }
    changed(); // signal
}

void StickerKeyFile::reloadIfChanged() {
    if (m_path.isEmpty()) {
        return;
    }
    const QFileInfo info(m_path);
    const qint64 size = info.exists() ? info.size() : -1;
    if (size != m_size || info.lastModified() != m_modified) {
        load();
    }
}

std::optional<sticker::DeviceKeys> StickerKeyFile::find(std::uint32_t serial) {
    reloadIfChanged();
    return m_keys ? m_keys->find(serial) : std::nullopt;
}

QString StickerKeyFile::nameOf(std::uint32_t serial) const {
    if (!m_keys) {
        return {};
    }
    const std::optional<sticker::DeviceKeys> keys = m_keys->find(serial);
    return keys ? toQString(keys->name) : QString();
}

Status StickerKeyFile::stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next) {
    reloadIfChanged();
    if (!m_keys) {
        return std::unexpected(makeError(ErrorCode::StickerUnknownDevice, "no key file loaded"));
    }
    Status staged = m_keys->stageNewSecret(serial, next);
    load(); // the file as written (or unchanged)
    return staged;
}

Status StickerKeyFile::commitNewSecret(std::uint32_t serial) {
    reloadIfChanged();
    if (!m_keys) {
        return std::unexpected(makeError(ErrorCode::StickerUnknownDevice, "no key file loaded"));
    }
    Status committed = m_keys->commitNewSecret(serial);
    load();
    return committed;
}

Status StickerKeyFile::rollbackNewSecret(std::uint32_t serial) {
    reloadIfChanged();
    if (!m_keys) {
        return std::unexpected(makeError(ErrorCode::StickerUnknownDevice, "no key file loaded"));
    }
    Status rolledBack = m_keys->rollbackNewSecret(serial);
    load();
    return rolledBack;
}

void StickerKeyFile::retranslate() {
    if (m_error.valid()) {
        load(); // the error texts are translated when the error is created
        return;
    }
    changed(); // signal
}

} // namespace hwio::gui
