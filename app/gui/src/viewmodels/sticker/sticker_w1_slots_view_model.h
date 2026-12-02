#pragma once

// StickerW1SlotsViewModel - the "1-Wire slots" tool of a STICKER tab's Tools page
// (plan/features/0043-sticker-nfc-gui-tools.md goal 5 and step 6; ADR-0457 point 1; the Manager's
// sticker_w1_slots_screen.dart; `hwio sticker w1-scan` / `w1-assign` / `w1-clear` are the
// behavioural reference).
//
// "Read" reads the four slot ROMs (sensors.sensor1_rom .. sensor4_rom, get_param) and "Scan" the
// 1-Wire bus (w1_scan). The user assigns a scanned ROM to a slot (a ROM sits in one slot at most:
// assigning it moves it), clears a slot (all zero = empty) or swaps two slots; nothing is sent
// until "Save to device", which writes the changed slots as one set_param with `save` (the STICKER
// restarts). Unsaved changes: Back, "Read" and closing the tab ask first
// (discardConfirmationNeeded, ConfirmDialog Discard / Stay;
// DeviceTabViewModel::unsavedChangesText).
//
// Ownership: child of StickerToolsViewModel (Qt parent). GUI thread only. Bounded: 4 slots,
// maxScanned ROMs of a scan.

#include "hwio/core/result.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerTabViewModel;

class StickerW1SlotsViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerToolsViewModel")

    // [{slot, rom, readRom, empty, changed}] (slot 1..4; rom "28FF0011223344AA", "" = empty).
    Q_PROPERTY(QVariantList slotRows READ slotRows NOTIFY changed)
    // [{rom, slot}] of the last scan (slot 0 = not assigned).
    Q_PROPERTY(QVariantList scanned READ scanned NOTIFY changed)
    Q_PROPERTY(bool hasSlots READ hasSlots NOTIFY changed)
    Q_PROPERTY(bool scannedOnce READ scannedOnce NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canRead READ canRead NOTIFY changed)
    Q_PROPERTY(bool canSave READ canSave NOTIFY changed)
    Q_PROPERTY(bool hasChanges READ hasChanges NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    static constexpr std::size_t slotCount = 4;
    static constexpr std::size_t maxScanned = 64;
    static constexpr std::size_t romSize = 8;

    StickerW1SlotsViewModel(DeviceTabViewModel* tab, QString busyPage, QObject* parent);

    [[nodiscard]] QVariantList slotRows() const;
    [[nodiscard]] QVariantList scanned() const;
    [[nodiscard]] bool hasSlots() const noexcept { return m_read.has_value(); }
    [[nodiscard]] bool scannedOnce() const noexcept { return m_scannedOnce; }
    [[nodiscard]] bool busy() const noexcept { return m_busy; }
    [[nodiscard]] bool canRead() const;
    [[nodiscard]] bool canSave() const;
    [[nodiscard]] bool hasChanges() const;
    [[nodiscard]] QString statusText() const { return m_status; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    // The guard's question ("" = nothing unsaved).
    [[nodiscard]] QString unsavedText() const;

    // Reads the slot ROMs (asks first when there are changes).
    Q_INVOKABLE void read();
    Q_INVOKABLE void scan();
    // The scanned `rom` into `slot` (1..4); a slot that held it is cleared.
    Q_INVOKABLE void assign(int slot, const QString& rom);
    Q_INVOKABLE void clear(int slot);
    Q_INVOKABLE void swap(int first, int second);
    Q_INVOKABLE void save();
    // Back to the read values.
    Q_INVOKABLE void revert();
    // Leaving the tool ("back"): false and the question when there are changes.
    Q_INVOKABLE bool guardLeave(const QString& action);
    // [Discard] of the guard: reverts, then does `action` ("read", "back").
    Q_INVOKABLE void confirmDiscard(const QString& action);
    Q_INVOKABLE void dismissError();

signals:
    void changed();
    void discardConfirmationNeeded(const QString& action, const QString& text);
    void backRequested(); // confirmDiscard("back")

private:
    using Rom = sticker::proto::Bytes;
    [[nodiscard]] static QString romText(const Rom& rom);
    [[nodiscard]] static bool isEmpty(const Rom& rom);
    void doRead();
    void finish(const QString& status);
    void setBusy(bool busy, const QString& text);

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;
    QString m_busyPage;
    std::optional<std::array<Rom, slotCount>> m_read;
    std::array<Rom, slotCount> m_form;
    std::vector<Rom> m_scanned; // ≤ maxScanned
    bool m_scannedOnce = false;
    bool m_busy = false;
    bool m_tabBusy = false;
    QString m_status;
    ErrorInfo m_error;
};

} // namespace hwio::gui
