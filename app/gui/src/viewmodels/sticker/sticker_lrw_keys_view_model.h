#pragma once

// StickerLrwKeysViewModel - the "LoRaWAN keys" tool of a STICKER tab's Tools page
// (plan/features/0043-sticker-nfc-gui-tools.md goal 6 and step 7; ADR-0457 point 1; the Manager's
// sticker_lrw_keys_screen.dart; `hwio sticker lrw-keys` is the behavioural reference).
//
// "Read keys" reads the LoRaWAN keys and identifiers of the STICKER on the reader (get_config,
// lorawan fields 5..12) and adds them to a session list (one entry per serial, a new read replaces
// it). Every key value is masked ("••••") until revealed per field on this page; revealed values
// are the only key text that reaches QML. The keys leave the page only by the user's explicit
// "Export" (JSON / CSV / text by extension, formats/lrw_keys.h) or "Copy" (text); they are never
// logged. "Clear list" forgets them. The list lives in this view model only (the session).
//
// Ownership: child of StickerToolsViewModel (Qt parent). GUI thread only. Bounded: maxDevices
// entries (100), 8 fields each.

#include "hwio/core/result.h"
#include "hwio/sticker/formats/lrw_keys.h"
#include "hwio/sticker/proto/messages.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerTabViewModel;

class StickerLrwKeysViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerToolsViewModel")

    // [{serial, name, fields: [{key, label, value, secret, revealed}]}], the newest read first.
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool full READ full NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    Q_PROPERTY(bool canRead READ canRead NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QString exportFileName READ exportFileName NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    static constexpr std::size_t maxDevices = 100;

    // `copy` writes the clipboard (AppViewModel::copyToClipboard).
    StickerLrwKeysViewModel(DeviceTabViewModel* tab,
                            std::function<void(const QString& text, const QString& toast)> copy,
                            QObject* parent);
    ~StickerLrwKeysViewModel() override;
    StickerLrwKeysViewModel(const StickerLrwKeysViewModel&) = delete;
    StickerLrwKeysViewModel& operator=(const StickerLrwKeysViewModel&) = delete;
    StickerLrwKeysViewModel(StickerLrwKeysViewModel&&) = delete;
    StickerLrwKeysViewModel& operator=(StickerLrwKeysViewModel&&) = delete;

    [[nodiscard]] QVariantList devices() const;
    [[nodiscard]] int count() const { return static_cast<int>(m_entries.size()); }
    [[nodiscard]] bool full() const { return m_entries.size() >= maxDevices; }
    [[nodiscard]] bool reading() const noexcept { return m_reading; }
    [[nodiscard]] bool canRead() const;
    [[nodiscard]] QString statusText() const { return m_status; }
    [[nodiscard]] QString exportFileName() const;
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] const std::vector<sticker::formats::LorawanEntry>& entries() const noexcept {
        return m_entries;
    }

    Q_INVOKABLE void read();
    // Shows or masks one key ("lorawan.lrw_appkey") of the entry of `serial`.
    Q_INVOKABLE void reveal(const QString& serial, const QString& key, bool shown);
    // .csv the CSV, .txt the text, else JSON. False and the error set when it fails.
    Q_INVOKABLE bool exportFile(const QUrl& url);
    // Copies the list as text ("Name: VALUE" lines per device).
    Q_INVOKABLE void copyAll();
    Q_INVOKABLE void clearList();
    Q_INVOKABLE void dismissError();
    void retranslate();

signals:
    void changed();

private:
    [[nodiscard]] std::string text() const;
    void wipe();

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;
    std::function<void(const QString&, const QString&)> m_copy;
    std::vector<sticker::formats::LorawanEntry> m_entries; // ≤ maxDevices, newest first
    std::vector<QString> m_names;                          // parallel to m_entries
    std::set<std::string> m_revealed;                      // "serial/key"
    bool m_reading = false;
    QString m_status;
    ErrorInfo m_error;
};

} // namespace hwio::gui
