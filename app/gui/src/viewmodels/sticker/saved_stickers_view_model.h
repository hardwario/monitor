#pragma once

// SavedStickersViewModel - the global page "Saved STICKERs" (plan/features/0068 phase D, steps D1
// and D2; ADR-0463, ADR-0467; ADR-0457: a global page like "STICKER templates", its tools are
// views of the page, no dialog but ConfirmDialog and the native file dialogs).
//
// The table of the database of saved STICKERs (StickerDatabaseService, asynchronous: the GUI
// thread never waits for the database): name, serial, tags, firmware, last seen and the key state
// ("Key saved" / "No key" / "Key change not finished"). Search (name, serial or tag; the
// database filters, requests are debounced and a newer one supersedes an older one), sort by
// column (here), multi-selection by serial. The current row (one) can be renamed, tagged and shows
// its change log. Views of the page (`view`):
//   "list"   - the table;
//   "add"    - Add… (serial, name, tags, secret key, optional vendor key). Keys are write-only:
//              typed into the form, turned into crypto::SecretKey inside add() and never shown
//              again; the page clears its key fields after the save (added()). A serial whose key
//              is saved already asks first (replaceKeyConfirmationNeeded → add(..., true));
//   "import" - the review of a key CSV (counts, skipped lines with the reason, the STICKERs whose
//              saved key differs - one choice for the whole import, D13), then Import;
//   "export" - With keys (plain-text warning) / Without keys, "Vendor keys" (off), "Tags" (on),
//              the selection or all (D11), the file name saved-stickers-<date>.csv.
// Delete… asks with the D16 text (deleteTitle / deleteText) before removeSelected().
//
// Security: no role, property, status text or log line contains a key (the service hands this
// class no key; the typed key text is never stored or echoed - validation says only what is
// wrong with it).
//
// Ownership: a global page view model, child of AppViewModel (Qt parent); the list model is its
// child. GUI thread only. Bounded: stickerdb::maxStickers rows (the database's bound), the change
// log of one STICKER (stickerdb::maxLogEntriesPerSticker), maxImportLines issue / conflict lines.

#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/types.h"
#include "viewmodels/error_info.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace hwio::gui {

class AppViewModel;
class StickerDatabaseService;
class SavedStickersViewModel;

class SavedStickerListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by SavedStickersViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class): Qt model roles are ints
        SerialRole = Qt::UserRole + 1, // "2162190413" (a QString: serials exceed int)
        NameRole,
        TagsRole,       // "office, floor 2"
        FirmwareRole,   // "2.0.1" or ""
        LastSeenRole,   // "2026-12-07 14:03" or "Never"
        KeyStateRole,   // "Key saved" / "No key" / "Key change not finished"
        KeyStateIdRole, // "saved" / "none" / "unfinished"
        SelectedRole,   // ticked for Delete… / Export… (selection)
        CurrentRole,    // the row the details (rename, tags, change log) belong to
    };
    Q_ENUM(Role)

    explicit SavedStickerListModel(SavedStickersViewModel& owner);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return rowCount(); }

    void reset();
    // SelectedRole / CurrentRole changed for every row.
    void marksChanged();

signals:
    void countChanged();

private:
    SavedStickersViewModel& m_owner;
};

class SavedStickersViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppViewModel")

    Q_PROPERTY(hwio::gui::SavedStickerListModel* stickers READ stickers CONSTANT)
    Q_PROPERTY(QString view READ view NOTIFY changed) // "list", "add", "import", "export"
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY changed) // Column
    Q_PROPERTY(bool sortAscending READ sortAscending NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed) // a change, import or export runs
    // "Saved STICKERs shown: 12 · selected: 3" ("" before the first answer).
    Q_PROPERTY(QString countText READ countText NOTIFY changed)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    // The result of the last action ("Saved: STICKER 2162190413.", "Exported: 128 STICKERs.").
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)
    // The current row: serial ("" = none), name, tags ("a, b"), key state text, its change log
    // [{when, kind, text}] (newest first).
    Q_PROPERTY(QString current READ current NOTIFY changed)
    Q_PROPERTY(QString currentName READ currentName NOTIFY changed)
    Q_PROPERTY(QString currentTags READ currentTags NOTIFY changed)
    Q_PROPERTY(QVariantList changeLog READ changeLog NOTIFY changed)
    Q_PROPERTY(bool changeLogLoading READ changeLogLoading NOTIFY changed)
    // Add…: the serial the form starts with ("Add its key…" of a STICKER tab).
    Q_PROPERTY(QString addSerial READ addSerial NOTIFY changed)
    // Import… review.
    Q_PROPERTY(QString importFileName READ importFileName NOTIFY changed)
    Q_PROPERTY(bool importReady READ importReady NOTIFY changed)
    Q_PROPERTY(QString importSummary READ importSummary NOTIFY changed)
    Q_PROPERTY(QStringList importIssues READ importIssues NOTIFY changed)
    Q_PROPERTY(QStringList importConflicts READ importConflicts NOTIFY changed)
    Q_PROPERTY(bool importCanApply READ importCanApply NOTIFY changed)
    // Export… options.
    Q_PROPERTY(bool exportWithKeys READ exportWithKeys WRITE setExportWithKeys NOTIFY changed)
    Q_PROPERTY(bool exportVendorKeys READ exportVendorKeys WRITE setExportVendorKeys NOTIFY changed)
    Q_PROPERTY(bool exportTags READ exportTags WRITE setExportTags NOTIFY changed)
    Q_PROPERTY(bool exportSelection READ exportSelection WRITE setExportSelection NOTIFY changed)

public:
    static constexpr const char* pageId = "sticker-saved";
    static constexpr std::chrono::milliseconds searchDelay{200};
    // Reloads after a change elsewhere (a STICKER read, a batch) are gathered.
    static constexpr std::chrono::milliseconds reloadDelay{500};
    static constexpr std::size_t maxImportLines = 200;
    static constexpr qsizetype maxSearchLength = 100;

    enum Column : std::uint8_t { // NOLINT(cppcoreguidelines-use-enum-class): QML ints
        NameColumn,
        SerialColumn,
        TagsColumn,
        FirmwareColumn,
        LastSeenColumn,
        KeyStateColumn,
    };
    Q_ENUM(Column)

    SavedStickersViewModel(StickerDatabaseService& database, QObject* parent);

    [[nodiscard]] SavedStickerListModel* stickers() const { return m_list; }
    [[nodiscard]] QString view() const { return m_view; }
    [[nodiscard]] QString search() const { return m_search; }
    void setSearch(const QString& text);
    [[nodiscard]] int sortColumn() const noexcept { return m_sortColumn; }
    [[nodiscard]] bool sortAscending() const noexcept { return m_sortAscending; }
    [[nodiscard]] bool loading() const noexcept { return m_loading; }
    [[nodiscard]] bool busy() const noexcept { return m_busy; }
    [[nodiscard]] QString countText() const;
    [[nodiscard]] int selectedCount() const { return static_cast<int>(m_selected.size()); }
    [[nodiscard]] QString statusText() const { return m_status; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] QString current() const;
    [[nodiscard]] QString currentName() const;
    [[nodiscard]] QString currentTags() const;
    [[nodiscard]] QVariantList changeLog() const { return m_changeLog; }
    [[nodiscard]] bool changeLogLoading() const noexcept { return m_changeLogLoading; }
    [[nodiscard]] QString addSerial() const { return m_addSerial; }
    [[nodiscard]] QString importFileName() const { return m_importFile; }
    [[nodiscard]] bool importReady() const { return m_plan != nullptr; }
    [[nodiscard]] QString importSummary() const;
    [[nodiscard]] QStringList importIssues() const;
    [[nodiscard]] QStringList importConflicts() const;
    [[nodiscard]] bool importCanApply() const;
    [[nodiscard]] bool exportWithKeys() const noexcept { return m_exportWithKeys; }
    void setExportWithKeys(bool on);
    [[nodiscard]] bool exportVendorKeys() const noexcept { return m_exportVendorKeys; }
    void setExportVendorKeys(bool on);
    [[nodiscard]] bool exportTags() const noexcept { return m_exportTags; }
    void setExportTags(bool on);
    [[nodiscard]] bool exportSelection() const noexcept { return m_exportSelection; }
    void setExportSelection(bool on);

    // The rows as shown (sorted), for the list model.
    [[nodiscard]] const std::vector<stickerdb::StickerSummary>& rows() const noexcept {
        return m_rows;
    }
    [[nodiscard]] bool isSelected(std::uint32_t serial) const {
        return m_selected.contains(serial);
    }
    [[nodiscard]] bool isCurrent(std::uint32_t serial) const {
        return m_current && *m_current == serial;
    }
    [[nodiscard]] static QString keyStateText(stickerdb::KeyState state);
    [[nodiscard]] static QString timeText(const std::optional<stickerdb::TimePoint>& at);

    // The list again from the database (also on databaseChanged, debounced).
    Q_INVOKABLE void refresh();
    // A header was clicked: sorts by `column`, again: the other direction.
    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE void setCurrent(const QString& serial);
    Q_INVOKABLE void toggleSelected(const QString& serial);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    // The Info page of a STICKER tab: the list filtered to `serial`, that row current.
    Q_INVOKABLE void showSerial(const QString& serial);
    Q_INVOKABLE void showList();
    Q_INVOKABLE void dismissError();

    // ---- Add… ----------------------------------------------------------------------------------
    Q_INVOKABLE void showAdd(const QString& serial = QString());
    // "" = valid. Never quote the typed key.
    Q_INVOKABLE [[nodiscard]] QString serialError(const QString& text) const;
    Q_INVOKABLE [[nodiscard]] QString keyError(const QString& text, bool required) const;
    Q_INVOKABLE [[nodiscard]] QString nameError(const QString& text) const;
    Q_INVOKABLE [[nodiscard]] QString tagsError(const QString& text) const;
    // Saves (asynchronously); false when refused at once (the validation says why). Success:
    // added(); a saved key would be replaced: replaceKeyConfirmationNeeded().
    Q_INVOKABLE bool add(const QString& serial, const QString& name, const QString& tags,
                         const QString& secretKey, const QString& vendorKey, bool replace = false);

    // ---- the current row ---------------------------------------------------------------------
    Q_INVOKABLE bool rename(const QString& serial, const QString& name);
    Q_INVOKABLE bool setTags(const QString& serial, const QString& tags);

    // ---- Delete… (D16) ---------------------------------------------------------------------
    Q_INVOKABLE [[nodiscard]] QString deleteTitle() const;
    Q_INVOKABLE [[nodiscard]] QString deleteText() const;
    Q_INVOKABLE void removeSelected();

    // ---- Import… / Export… (D2) ----------------------------------------------------------------
    Q_INVOKABLE void importFile(const QUrl& url);
    Q_INVOKABLE void applyImport(bool useFileKeys);
    Q_INVOKABLE void showExport();
    // Settings → STICKER "Export…" (D12): every saved STICKER, with keys and vendor keys (a
    // complete key backup, which ends the reminder).
    Q_INVOKABLE void showExportWithKeys();
    Q_INVOKABLE [[nodiscard]] QString exportFileName() const;
    Q_INVOKABLE void exportTo(const QUrl& url);

    void retranslate();

signals:
    void changed();
    // Add… saved: the page clears the form (its key fields first).
    void added();
    // Add… was opened (showAdd): the form starts empty with `serial` ("" = none).
    void addFormOpened(const QString& serial);
    // Add… would replace the saved key of `serial`: [Replace] → add(..., true).
    void replaceKeyConfirmationNeeded(const QString& title);

private:
    void load();
    void sortRows();
    void loadChangeLog();
    [[nodiscard]] static QVariantMap changeLogEntry(const stickerdb::LogEntry& entry);
    void setError(const Error& error);
    void setView(const QString& view);
    [[nodiscard]] const stickerdb::StickerSummary* row(std::uint32_t serial) const;
    [[nodiscard]] static std::optional<std::uint32_t> parseSerial(const QString& text);
    [[nodiscard]] static std::vector<std::string> parseTags(const QString& text);

    StickerDatabaseService& m_database;
    SavedStickerListModel* m_list = nullptr; // child
    QTimer m_searchTimer;
    QTimer m_reloadTimer;
    QString m_view = QStringLiteral("list");
    QString m_search;
    int m_sortColumn = SerialColumn;
    bool m_sortAscending = true;
    bool m_loading = false;
    bool m_loaded = false;
    bool m_busy = false;
    std::uint64_t m_generation = 0; // the newest list request (an older answer is dropped)
    std::vector<stickerdb::StickerSummary> m_rows; // ≤ stickerdb::maxStickers
    QSet<std::uint32_t> m_selected;                // serials, ≤ m_rows
    std::optional<std::uint32_t> m_current;
    QVariantList m_changeLog; // ≤ stickerdb::maxLogEntriesPerSticker
    bool m_changeLogLoading = false;
    std::uint64_t m_logGeneration = 0;
    QString m_addSerial;
    QString m_status;
    ErrorInfo m_error;
    std::optional<Error> m_errorSource; // kept to translate again
    QString m_importFile;
    std::shared_ptr<const stickerdb::ImportPlan> m_plan;
    bool m_exportWithKeys = false;
    bool m_exportVendorKeys = false;
    bool m_exportTags = true;
    bool m_exportSelection = false;
};

} // namespace hwio::gui
