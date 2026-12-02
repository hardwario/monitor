#pragma once

// StickerHistoryViewModel - the History tool of a STICKER tab's Tools page
// (plan/features/0043-sticker-nfc-gui-tools.md goal 4 and step 5; ADR-0457 point 1; the Manager's
// sticker_history_screen.dart; `hwio sticker history` is the behavioural reference).
//
// "Read history" pages through req_history_page on the tab's StickerSession: one page per
// operation (StickerClient::historyPage), the next one requested from the GUI thread when the
// previous arrived (start_ord = next_ord), so progress ("Page 3 of 12") shows after each page and
// Cancel stops between pages without stopping the session (the page in flight is dropped). The
// download runs on while another tab or page is shown; the tab is busy meanwhile (closing it
// asks). Every page is decoded (formats::decodeHistoryFrame); columns of several pages are merged
// by history entry and slot type in first-seen order, as the CSV export.
//
// Shown: a summary card (summaryRows), one chart per column (HistorySeriesModel, points scaled to
// 0..1 for QtQuick Shapes; no QtCharts, ADR-0002), the table newest first (HistoryTableModel);
// "Export CSV" writes formats::buildHistoryCsv (Manager history_csv.dart columns).
//
// Ownership: child of StickerToolsViewModel (Qt parent); the models are its children. GUI thread
// only. Bounded: sticker::maxHistoryRecords (4000) records, maxPages pages, maxColumns columns,
// maxChartPoints points per chart.

#include "hwio/core/result.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/messages.h"
#include "viewmodels/error_info.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QModelIndex>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerHistoryViewModel;
class StickerTabViewModel;

// The records, newest first.
class StickerHistoryTableModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerHistoryViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class): Qt model roles are ints
        TimeRole = Qt::UserRole + 1, // "2026-11-06 10:00:00" (local) or "+900 s"
        ValuesRole,                  // QStringList, one per column ("" = absent)
    };
    Q_ENUM(Role)

    explicit StickerHistoryTableModel(StickerHistoryViewModel& owner);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return rowCount(); }

    void reset();

signals:
    void countChanged();

private:
    StickerHistoryViewModel& m_owner;
};

// One chart per column.
class StickerHistorySeriesModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerHistoryViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class): Qt model roles are ints
        TitleRole = Qt::UserRole + 1, // "Temperature (°C)"
        PointsRole,                   // list<point>, x and y in 0..1 (y up), ≤ maxChartPoints
        MinTextRole,                  // "20.5 °C"
        MaxTextRole,
        LastTextRole,
        FromTextRole, // the time of the first point
        ToTextRole,
        ValueCountRole,
    };
    Q_ENUM(Role)

    explicit StickerHistorySeriesModel(StickerHistoryViewModel& owner);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return rowCount(); }

    void reset();

signals:
    void countChanged();

private:
    StickerHistoryViewModel& m_owner;
};

class StickerHistoryViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerToolsViewModel")

    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool hasData READ hasData NOTIFY changed)
    Q_PROPERTY(bool complete READ complete NOTIFY changed) // the last download read every page
    Q_PROPERTY(int pages READ pages NOTIFY changed)
    Q_PROPERTY(int records READ records NOTIFY changed)
    // 0..1 while the page count is known, -1 otherwise.
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    // [{label, value}] of the summary card.
    Q_PROPERTY(QVariantList summaryRows READ summaryRows NOTIFY changed)
    // The column headings of the table ["Temperature (°C)", ...].
    Q_PROPERTY(QStringList columnTitles READ columnTitles NOTIFY changed)
    Q_PROPERTY(hwio::gui::StickerHistoryTableModel* table READ table CONSTANT)
    Q_PROPERTY(hwio::gui::StickerHistorySeriesModel* series READ series CONSTANT)
    Q_PROPERTY(QString exportFileName READ exportFileName NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    static constexpr std::size_t maxPages = 4000;      // each page has at least one record
    static constexpr std::size_t maxColumns = 64;      // 24 entries x slot types seen
    static constexpr std::size_t maxChartPoints = 500; // per chart (evenly sampled)

    // `busyPage`: the page id the tab is busy with while the download runs.
    StickerHistoryViewModel(DeviceTabViewModel* tab, QString busyPage, QObject* parent);

    [[nodiscard]] bool running() const noexcept { return m_running; }
    [[nodiscard]] bool canStart() const;
    [[nodiscard]] bool hasData() const noexcept { return !m_rows.empty(); }
    [[nodiscard]] bool complete() const noexcept { return m_complete; }
    [[nodiscard]] int pages() const { return static_cast<int>(m_frames.size()); }
    [[nodiscard]] int records() const { return static_cast<int>(m_rows.size()); }
    [[nodiscard]] double progress() const;
    [[nodiscard]] QString progressText() const;
    [[nodiscard]] QString statusText() const { return m_status; }
    [[nodiscard]] QVariantList summaryRows() const;
    [[nodiscard]] QStringList columnTitles() const;
    [[nodiscard]] StickerHistoryTableModel* table() const { return m_table; }
    [[nodiscard]] StickerHistorySeriesModel* series() const { return m_series; }
    [[nodiscard]] QString exportFileName() const;
    [[nodiscard]] ErrorInfo error() const { return m_error; }

    // Reads the whole history again (the earlier data goes).
    Q_INVOKABLE void start();
    // Stops after the page in flight (dropped); the pages read so far stay.
    Q_INVOKABLE void cancel();
    // Writes the history CSV. False and the error set when it fails.
    Q_INVOKABLE bool exportCsv(const QUrl& url);
    Q_INVOKABLE void dismissError();
    void retranslate();

    // ---- for the models ------------------------------------------------------------------------
    struct Row {
        std::int64_t time = 0;
        bool absolute = false;
        std::vector<std::optional<double>> values; // per merged column
    };
    [[nodiscard]] const std::vector<Row>& rows() const noexcept { return m_rows; } // newest first
    [[nodiscard]] const std::vector<sticker::formats::HistoryColumn>& columns() const noexcept {
        return m_columns;
    }
    [[nodiscard]] static QString timeText(const Row& row);
    [[nodiscard]] QString valueText(std::size_t column, double value) const;
    [[nodiscard]] QString columnTitle(std::size_t column) const;

signals:
    void changed();

private:
    void requestPage();
    void onPage(std::uint64_t run, Result<sticker::proto::HistoryFrame> page);
    void addFrame(sticker::formats::DecodedHistoryFrame frame);
    void finish(bool complete);
    void clearBusy();

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;
    QString m_busyPage;
    StickerHistoryTableModel* m_table = nullptr;                 // child
    StickerHistorySeriesModel* m_series = nullptr;               // child
    std::vector<sticker::formats::DecodedHistoryFrame> m_frames; // ≤ maxPages (CSV export)
    std::vector<sticker::formats::HistoryColumn> m_columns;      // merged, ≤ maxColumns
    std::vector<Row> m_rows; // newest first, ≤ sticker::maxHistoryRecords
    sticker::proto::ReqHistoryPage m_request;
    std::uint64_t m_run = 0; // the download a page belongs to (a cancelled one is dropped)
    std::uint32_t m_frameCount = 0;
    std::uint32_t m_intervalS = 0;
    bool m_running = false;
    bool m_complete = false;
    bool m_busy = false;
    QString m_status;
    ErrorInfo m_error;
};

} // namespace hwio::gui
