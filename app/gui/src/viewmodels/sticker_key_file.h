#pragma once

// StickerKeyFile - the STICKER key file of the GUI (plan/features/0042-sticker-nfc-gui-core.md,
// Settings → STICKER and the unknown-device view; ADR-0344, ADR-0348; amendment 2026-12-01: no
// "Advanced tools" toggle, ADR-0455).
//
// The path is the setting `sticker/keysFile` (registerKeys); the file is loaded with
// sticker::KeyStore (bounded: KeyStore::maxFileSize, KeyStore::maxRows) when the path is set and
// again when the file changed on disk (size or modification time) before a lookup. QML sees only
// the path, the status ("12 devices", the load error) and the warnings (at most maxWarnings
// lines; they never contain key material). The keys themselves leave this class only as
// sticker::DeviceKeys (SecretKey clones) through find(), for the STICKER tab that hands them to
// the session's worker thread.
//
// Ownership: a child of AppViewModel (property `stickerKeys`). GUI thread only.

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"
#include "settings_store.h"
#include "viewmodels/error_info.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QtQmlIntegration>

#include <cstdint>
#include <optional>

namespace hwio::gui {

// The key file is the GUI's IKeyProvider (plan 0068 A1).
class StickerKeyFile : public QObject, public sticker::IKeyProvider {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppViewModel")

    // The chosen file (native separators), "" = none.
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(int deviceCount READ deviceCount NOTIFY changed)
    // "Devices in the key file: 12" / "No key file chosen." / the load error's message.
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)
    // "Line 3: ..." (at most maxWarnings; warningCount counts all).
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(int warningCount READ warningCount NOTIFY changed)

public:
    static constexpr int maxWarnings = 20;
    static constexpr qsizetype maxPathChars = 4096;

    // `store` may be null (tests of other parts: no file).
    StickerKeyFile(SettingsStore* store, QObject* parent);

    // sticker/keysFile.
    static void registerKeys(SettingsStore& store);

    [[nodiscard]] QString path() const { return m_path; }
    [[nodiscard]] bool loaded() const noexcept { return m_keys.has_value(); }
    [[nodiscard]] int deviceCount() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] QStringList warnings() const;
    [[nodiscard]] int warningCount() const;

    // Chooses the file (a local file URL from a FileDialog) and loads it; false when the URL is
    // not a local file or the setting could not be written.
    Q_INVOKABLE bool setFile(const QUrl& url);
    Q_INVOKABLE void clear();
    // Loads the file again.
    Q_INVOKABLE void reload();

    // The keys of `serial` (the file is loaded again first when it changed on disk); nullopt when
    // no file is chosen, it could not be loaded or has no row for that serial.
    [[nodiscard]] std::optional<sticker::DeviceKeys> find(std::uint32_t serial) override;
    // The name of `serial` in the file ("" = none) without reloading.
    [[nodiscard]] QString nameOf(std::uint32_t serial) const;
    // Plan 0043 step 8 (ADR-0344): a key change - staged before the command is sent (the current
    // key becomes previous_secret_key), committed when the STICKER answered with the new key,
    // rolled back when it certainly did not apply it. The file is written by sticker::KeyStore
    // (FILE.bak, atomic rename); the file is loaded again afterwards. Errors as KeyStore
    // (sticker.keys_write_failed: nothing may be sent), sticker.unknown_device (no file loaded).
    [[nodiscard]] Status stageNewSecret(std::uint32_t serial,
                                        const crypto::SecretKey& next) override;
    [[nodiscard]] Status commitNewSecret(std::uint32_t serial) override;
    [[nodiscard]] Status rollbackNewSecret(std::uint32_t serial) override;

    void retranslate();

signals:
    void changed();

private:
    void load();
    void reloadIfChanged();
    [[nodiscard]] bool writePath(const QString& path);

    QPointer<SettingsStore> m_store;
    QString m_path;
    std::optional<sticker::KeyStore> m_keys;
    ErrorInfo m_error;
    QDateTime m_modified; // of the loaded file
    qint64 m_size = -1;   // of the loaded file
};

} // namespace hwio::gui
