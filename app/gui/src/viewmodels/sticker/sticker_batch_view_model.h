#pragma once

// StickerBatchViewModel - the Batch tool of a STICKER tab's Tools page
// (plan/features/0043-sticker-nfc-gui-tools.md step 3; plan/features/0068-sticker-batch-changes-
// and-device-database.md step A3; ADR-0457 point 1, ADR-0465, ADR-0350; `hwio sticker batch scan`
// and `batch change` are the behavioural reference).
//
// Two modes:
// - Read: every STICKER placed on the tab's reader is read (basic info and the configuration)
//   and listed once per serial; placing a listed STICKER again reads it again and refreshes its
//   row. "Export all" writes the configurations read as the Manager's batch export (JSON envelope
//   or CSV by extension; never the LoRaWAN keys).
// - Change (plan 0068): the settings to change are selected in a blank configuration form
//   (form(), StickerConfigViewModel BatchForm); each STICKER placed is read, compared and written
//   only where it differs (device::changeSticker on the session's worker, with save, no wait for
//   the restart). Rows: "Reading…", "Already has these settings.", "Settings changed: N. The
//   STICKER restarts.", "Not confirmed — place it again to check.", or the error with what to do.
//   After each result the session is cancelled (MB_EN cleared) and the next STICKER is read only
//   once the reader was seen without a tag. Counters, a visual signal per result
//   (lastResult / resultCount; the sound hook soundRequested() when the setting
//   sticker/batchSound is on - Monitor has no sound output yet) and "Export report…"
//   (device::buildBatchReportCsv: serial, name, result, changed settings, error id, time).
//
// In both modes a STICKER that cannot be opened (device::classifyBatchOpenError Device: legacy
// firmware, no power, unsupported configuration version, ...) or whose key is refused is a failed
// row and the run continues once the STICKER was lifted; only reader-level errors stop the run.
//
// The reader: the run reads with its own StickerTabViewModel (the "engine", same services as the
// tab: registry, NFC service, key file), so a STICKER placed during the run is listed here and
// never opens a tab of its own. Start takes the tab's open session (the tab's STICKER is read
// first; the tab shows "Not on the reader" meanwhile and is busy: closing it asks); Stop gives the
// session back when the tab's own STICKER is the one on the reader, else the engine's session is
// cancelled (non-blocking) and the tab keeps its data until "Read again". The run continues while
// another tab or page is shown.
//
// Ownership: child of StickerToolsViewModel (Qt parent); the engine, the form and the list model
// are its children. GUI thread only. Bounded: maxDevices rows (1000), the template list by
// TemplateStore::maxTemplates.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/sticker_batch_change.h"
#include "hwio/sticker/formats/config_file.h"
#include "hwio/sticker/proto/messages.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_config_view_model.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class SettingsStore;
class StickerBatchViewModel;
class StickerTabViewModel;

class StickerBatchDeviceListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerBatchViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class): Qt model roles are ints
        SerialRole = Qt::UserRole + 1, // "2162190413", "" = not known (it failed before)
        NameRole,                      // from the key file, "" = none
        FirmwareRole,                  // "2.0.0"
        // "reading" | "read" | "unknown" | "unchanged" | "written" | "notConfirmed" | "failed"
        StateRole,
        StatusRole, // translated ("Read", "Already has these settings.", the error)
        HintRole,   // translated: what to do (failed rows), "" = none
        ReadsRole,  // how often it was read in this run
    };
    Q_ENUM(Role)

    explicit StickerBatchDeviceListModel(StickerBatchViewModel& owner);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return rowCount(); }

    void rowChanged(int row);
    void rowInserted(int row);
    void reset();

signals:
    void countChanged();

private:
    StickerBatchViewModel& m_owner;
};

class StickerBatchViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerToolsViewModel")

    // "read" | "change" (plan 0068); not while scanning.
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool full READ full NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int readCount READ readCount NOTIFY changed) // rows with a configuration
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QStringList templateNames READ templateNames NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(QString exportFileName READ exportFileName NOTIFY changed)
    Q_PROPERTY(hwio::gui::StickerBatchDeviceListModel* devices READ devices CONSTANT)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)
    // ---- plan 0068: Change mode ----------------------------------------------------------------
    Q_PROPERTY(hwio::gui::StickerConfigViewModel* form READ form CONSTANT)
    Q_PROPERTY(int changedCount READ changedCount NOTIFY changed)     // written
    Q_PROPERTY(int unchangedCount READ unchangedCount NOTIFY changed) // already set
    Q_PROPERTY(int failedCount READ failedCount NOTIFY changed)       // failed and not confirmed
    // "Changed 12 · Already set 3 · Failed 1" ("" before the first result).
    Q_PROPERTY(QString countersText READ countersText NOTIFY changed)
    // The state of the latest result ("" = none) and a counter that changes with every result:
    // the page flashes a signal of that kind.
    Q_PROPERTY(QString lastResult READ lastResult NOTIFY changed)
    Q_PROPERTY(int resultCount READ resultCount NOTIFY changed)
    Q_PROPERTY(bool canExportReport READ canExportReport NOTIFY changed)
    Q_PROPERTY(QString reportFileName READ reportFileName NOTIFY changed)

public:
    static constexpr std::size_t maxDevices = device::maxBatchRows; // plan 0043 / 0068: ≤ 1000
    // Plan 0068: a sound per batch result (Settings; Monitor has no sound output yet: the hook
    // soundRequested() only).
    static constexpr const char* soundKey = "sticker/batchSound";

    struct Row {
        std::optional<std::uint32_t> serial; // none: the STICKER failed before its basic info
        QString name;
        QString firmware;
        QString state;
        QString status;
        QString hint;
        int reads = 0;
        std::optional<sticker::formats::DeviceConfig> config; // Read mode: read
        std::optional<device::StickerBatchResult> result;     // Change mode (and open failures)
    };

    // `busyPage`: the page the tab is busy with while scanning; `templatesDir`: the template
    // folder (setting sticker/templatesDir); `sound`: whether sticker/batchSound is on (may be
    // empty: off).
    StickerBatchViewModel(DeviceTabViewModel* tab, QString busyPage,
                          std::function<std::filesystem::path()> templatesDir,
                          std::function<bool()> sound, QObject* parent);
    ~StickerBatchViewModel() override;
    StickerBatchViewModel(const StickerBatchViewModel&) = delete;
    StickerBatchViewModel& operator=(const StickerBatchViewModel&) = delete;
    StickerBatchViewModel(StickerBatchViewModel&&) = delete;
    StickerBatchViewModel& operator=(StickerBatchViewModel&&) = delete;

    // sticker/batchSound (bool, default off).
    static void registerKeys(SettingsStore& store);

    [[nodiscard]] QString mode() const;
    void setMode(const QString& mode);
    [[nodiscard]] bool changeMode() const noexcept { return m_change; }
    [[nodiscard]] bool scanning() const noexcept { return m_scanning; }
    [[nodiscard]] bool canStart() const;
    [[nodiscard]] bool full() const noexcept { return m_rows.size() >= maxDevices; }
    [[nodiscard]] int count() const { return static_cast<int>(m_rows.size()); }
    [[nodiscard]] int readCount() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] QStringList templateNames() const { return m_templateNames; }
    [[nodiscard]] bool canExport() const { return readCount() > 0; }
    [[nodiscard]] QString exportFileName() const;
    [[nodiscard]] StickerBatchDeviceListModel* devices() const { return m_devices; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] const std::vector<Row>& rows() const noexcept { return m_rows; }
    [[nodiscard]] StickerConfigViewModel* form() const { return m_form; }
    [[nodiscard]] int changedCount() const;
    [[nodiscard]] int unchangedCount() const;
    [[nodiscard]] int failedCount() const;
    [[nodiscard]] QString countersText() const;
    [[nodiscard]] QString lastResult() const { return m_lastResult; }
    [[nodiscard]] int resultCount() const noexcept { return m_resultCount; }
    [[nodiscard]] bool canExportReport() const;
    [[nodiscard]] static QString reportFileName();
    // Test seam: the reader is watched for the STICKER to be lifted before the next read.
    [[nodiscard]] bool waitingForRemoval() const noexcept { return m_waitingForRemoval; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    // Empties the list (not while scanning).
    Q_INVOKABLE void clear();
    // The template list again (the folder may have changed).
    Q_INVOKABLE void refreshTemplates();
    // Read mode, "Export all": .csv the config CSV, else the JSON envelope. False and the error
    // set when it fails.
    Q_INVOKABLE bool exportAll(const QUrl& url);
    // Change mode, "Export report…": the CSV of the results. False and the error set when it
    // fails.
    Q_INVOKABLE bool exportReport(const QUrl& url);
    // Change mode, "Fill from template…" / "Fill from file…" (a config file with one
    // configuration; a local file URL from the native file dialog). False and the error set when
    // it fails.
    Q_INVOKABLE bool fillFromTemplate(const QString& name);
    Q_INVOKABLE bool fillFromFile(const QUrl& url);
    Q_INVOKABLE void dismissError();
    void retranslate();

signals:
    void changed();
    // Plan 0068: the hook for a sound per result (only while sticker/batchSound is on); `kind` is
    // the row state ("written", "unchanged", "failed", "notConfirmed").
    void soundRequested(const QString& kind);

private:
    void onIdentified(const sticker::proto::BasicInfo& basic);
    void onOpenFailed(const Error& error);
    void onKeysRefused(const Error& error);
    void onNoKeys(const std::optional<Error>& error);
    void readCurrent();
    void onRead(std::uint32_t serial, Result<sticker::proto::ConfigValues> config);
    void changeCurrent(std::uint32_t serial);
    void onChanged(std::uint32_t serial, Result<device::StickerBatchResult> result);
    // A per-STICKER result of the Change mode (or a failed row of either mode): the row, the
    // counters, the signal and the record hook; `endSession` cancels the engine's session and
    // waits for the STICKER to be lifted.
    void finishRow(int row, device::StickerBatchResult result, bool endSession);
    // The next STICKER is read once the reader was seen without a tag.
    void waitForRemoval();
    void onReaders();
    void reopenLater();
    // Plan 0043 (merge 2026-12-02): the tab's hold on the reader ends once the engine let it go.
    void releaseReaderWhenFree();
    void holdNfc(bool hold);
    // The row of `serial` (added when new and not full); -1 when the list is full.
    int rowOf(std::uint32_t serial, bool add);
    // A row without a serial (a STICKER that failed before its basic info); -1 when full.
    int addUnknownRow();
    void setRow(int row, const QString& state, const QString& status, const QString& hint = {});
    [[nodiscard]] int rowsInState(const QString& state) const;
    [[nodiscard]] std::vector<sticker::formats::DeviceConfig> exportDevices() const;
    [[nodiscard]] static QString resultText(const device::StickerBatchResult& result);

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;  // the tab's
    StickerTabViewModel* m_engine = nullptr;  // child: reads the STICKERs of the run
    StickerConfigViewModel* m_form = nullptr; // child: the blank form of the Change mode
    QString m_busyPage;
    std::function<std::filesystem::path()> m_templatesDir;
    std::function<bool()> m_sound;
    StickerBatchDeviceListModel* m_devices = nullptr; // child
    std::vector<Row> m_rows;                          // ≤ maxDevices, in the order first read
    class Recorder;
    std::unique_ptr<Recorder> m_recorder;            // outlives m_run (declared first)
    std::optional<device::StickerBatchChange> m_run; // Change mode: the engine of the run
    QString m_reader;
    bool m_change = false; // Change mode
    bool m_scanning = false;
    bool m_busy = false;
    bool m_reopenPending = false;
    bool m_holdingReader = false; // the tab holds m_reader for the scan (DeviceTabViewModel)
    bool m_nfcHeld = false;       // a reference of the NfcService for the removal watch
    bool m_waitingForRemoval = false;
    QStringList m_templateNames; // ≤ TemplateStore::maxTemplates
    QString m_status;
    QString m_lastResult;
    int m_resultCount = 0;
    ErrorInfo m_error;
};

} // namespace hwio::gui
