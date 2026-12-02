#pragma once

// NfcPickerViewModel - the NFC view of a tab's "Choose device" page
// (plan/features/0042-sticker-nfc-gui-core.md, "Choose device → NFC"; ADR-0348).
//
// The readers of the application's NfcService (NfcReaderListModel) with their tag state; a single
// usable reader is preselected. While `active` (the NFC view is visible) the picker holds a
// reference of the service. When the selected reader has a STICKER on it and no tab uses that
// reader, readRequested(reader) is emitted once (the tab reads the STICKER: "Reading STICKER…");
// it is emitted again only after the tag left the reader, the selection changed, the view became
// visible again or retry() - so a STICKER that could not be read is not read in a loop.
//
// Status line: "Place the STICKER on the reader." → "Reading STICKER…" (setReading) → the tab
// opens; a failed read shows its error (setReadError) until the next attempt.
//
// Ownership: child of its DeviceTabViewModel (Qt parent). GUI thread only.

#include "viewmodels/error_info.h"
#include "viewmodels/nfc_reader_list_model.h"

#include <QObject>
#include <QString>
#include <QtQmlIntegration>

#include <functional>
#include <optional>

namespace hwio::gui {

class NfcService;

class NfcPickerViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(hwio::gui::NfcReaderListModel* readers READ readers CONSTANT)
    Q_PROPERTY(int selectedRow READ selectedRow WRITE setSelectedRow NOTIFY selectionChanged)
    // The first reader list arrived (the empty state may show).
    Q_PROPERTY(bool scanned READ scanned NOTIFY changed)
    // PC/SC cannot be used (dependency.pcsc_not_found, ...): an ErrorPanel instead of the list.
    Q_PROPERTY(hwio::gui::ErrorInfo serviceError READ serviceError NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    // Why the last read failed (invalid: none or a new attempt runs).
    Q_PROPERTY(hwio::gui::ErrorInfo readError READ readError NOTIFY changed)
    // Plan 0058 (C4): "Update over J-Link…" for sticker.legacy_firmware ("" = none).
    Q_PROPERTY(QString readErrorActionText READ readErrorActionText NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)

public:
    struct Hooks {
        // The 0-based index of another tab that uses this reader (an open STICKER session), or -1.
        std::function<int(const QString& reader)> tabUsingReader;
    };

    // `service` may be null (no NFC list; tests of other parts).
    NfcPickerViewModel(NfcService* service, Hooks hooks, QObject* parent);
    ~NfcPickerViewModel() override; // releases the service reference when active
    NfcPickerViewModel(const NfcPickerViewModel&) = delete;
    NfcPickerViewModel& operator=(const NfcPickerViewModel&) = delete;
    NfcPickerViewModel(NfcPickerViewModel&&) = delete;
    NfcPickerViewModel& operator=(NfcPickerViewModel&&) = delete;

    [[nodiscard]] bool active() const noexcept { return m_active; }
    void setActive(bool active);
    [[nodiscard]] NfcReaderListModel* readers() const { return m_readers; }
    [[nodiscard]] int selectedRow() const noexcept { return m_selectedRow; }
    void setSelectedRow(int row);
    [[nodiscard]] bool scanned() const;
    [[nodiscard]] ErrorInfo serviceError() const;
    [[nodiscard]] bool reading() const noexcept { return m_reading; }
    [[nodiscard]] ErrorInfo readError() const { return m_readError; }
    [[nodiscard]] QString readErrorActionText() const;
    [[nodiscard]] QString statusText() const;
    // The selected reader's name ("" = none).
    [[nodiscard]] QString selectedReader() const;

    // A click on a row: selects it, or switches to the tab that uses the reader.
    Q_INVOKABLE void choose(int row);
    // Reads the reader list again.
    Q_INVOKABLE void refresh();
    // Reads the STICKER on the selected reader again (after a failed read).
    Q_INVOKABLE void retry();

    // The tab: a read runs / ended with `error` (nullopt: it worked or was handed on).
    void setReading(bool reading);
    void setReadError(const std::optional<ErrorInfo>& error);
    // Re-reads the service (also after another tab changed its reader).
    void update();
    void retranslate();

signals:
    void activeChanged();
    void selectionChanged();
    void changed();
    void tabActivationRequested(int tabIndex);
    void readRequested(const QString& reader);

private:
    void preselect();
    void maybeRequestRead();

    NfcService* m_service; // non-owning, owned by AppViewModel (outlives the tabs)
    Hooks m_hooks;
    NfcReaderListModel* m_readers = nullptr; // child
    std::optional<QString> m_selected;       // the selected reader's name
    int m_selectedRow = -1;
    bool m_active = false;
    bool m_reading = false;
    bool m_armed = true; // the next tag on the selected reader is read
    ErrorInfo m_readError;
};

} // namespace hwio::gui
