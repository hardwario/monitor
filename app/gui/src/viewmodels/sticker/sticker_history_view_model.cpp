#include "viewmodels/sticker/sticker_history_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker/sticker_files.h"
#include "viewmodels/sticker_tab_view_model.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QLoggingCategory>
#include <QModelIndex>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>
#include <QtTypes>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

namespace formats = sticker::formats;
namespace files = sticker_files;

QString utf8(const std::string& text) { return QString::fromStdString(text); }

// A value of one column of the history.
struct ChartPoint {
    std::int64_t time;
    double value;
    const StickerHistoryViewModel::Row* row;
};

// The values of `column`, oldest first.
std::vector<ChartPoint> columnPoints(const std::vector<StickerHistoryViewModel::Row>& rows,
                                     std::size_t column) {
    std::vector<ChartPoint> points;
    for (const StickerHistoryViewModel::Row& row : std::ranges::reverse_view(rows)) {
        const std::optional<double> value =
            column < row.values.size() ? row.values.at(column) : std::nullopt;
        if (value) {
            points.push_back(ChartPoint{.time = row.time, .value = *value, .row = &row});
        }
    }
    return points;
}

// The chart of `points`: x and y in 0..1 (y up), evenly sampled down to maxChartPoints (the last
// point always kept); `low` and `high` are the smallest and the largest value.
QList<QPointF> chartPoints(const std::vector<ChartPoint>& points, double low, double high) {
    QList<QPointF> scaled;
    if (points.empty()) {
        return scaled;
    }
    const auto t0 = static_cast<double>(points.front().time);
    const double span = static_cast<double>(points.back().time) - t0;
    const double range = high - low;
    const std::size_t step = (points.size() + StickerHistoryViewModel::maxChartPoints - 1) /
                             StickerHistoryViewModel::maxChartPoints;
    for (std::size_t i = 0; i < points.size(); i += std::max<std::size_t>(step, 1)) {
        const ChartPoint& point = points.at(i);
        scaled.append(QPointF(span > 0 ? (static_cast<double>(point.time) - t0) / span : 0.5,
                              range > 0 ? (point.value - low) / range : 0.5));
    }
    if (const ChartPoint& last = points.back(); scaled.size() < 2 || scaled.back().x() < 1.0) {
        scaled.append(QPointF(span > 0 ? 1.0 : 0.5, range > 0 ? (last.value - low) / range : 0.5));
    }
    return scaled;
}

} // namespace

// ---- StickerHistoryTableModel -------------------------------------------------------------------

StickerHistoryTableModel::StickerHistoryTableModel(StickerHistoryViewModel& owner)
    : QAbstractListModel(&owner), m_owner(owner) {}

int StickerHistoryTableModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_owner.rows().size());
}

QHash<int, QByteArray> StickerHistoryTableModel::roleNames() const {
    return {{TimeRole, "time"}, {ValuesRole, "values"}};
}

QVariant StickerHistoryTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const StickerHistoryViewModel::Row& row =
        m_owner.rows().at(static_cast<std::size_t>(index.row()));
    switch (role) {
    case TimeRole:
        return StickerHistoryViewModel::timeText(row);
    case ValuesRole: {
        QStringList values;
        for (std::size_t column = 0; column < m_owner.columns().size(); ++column) {
            const std::optional<double> value =
                column < row.values.size() ? row.values.at(column) : std::nullopt;
            values.append(value ? m_owner.valueText(column, *value) : QString());
        }
        return values;
    }
    default:
        return {};
    }
}

void StickerHistoryTableModel::reset() {
    beginResetModel();
    endResetModel();
    emit countChanged();
}

// ---- StickerHistorySeriesModel ------------------------------------------------------------------

StickerHistorySeriesModel::StickerHistorySeriesModel(StickerHistoryViewModel& owner)
    : QAbstractListModel(&owner), m_owner(owner) {}

int StickerHistorySeriesModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_owner.columns().size());
}

QHash<int, QByteArray> StickerHistorySeriesModel::roleNames() const {
    return {{TitleRole, "title"},     {PointsRole, "points"},        {MinTextRole, "minText"},
            {MaxTextRole, "maxText"}, {LastTextRole, "lastText"},    {FromTextRole, "fromText"},
            {ToTextRole, "toText"},   {ValueCountRole, "valueCount"}};
}

QVariant StickerHistorySeriesModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const auto column = static_cast<std::size_t>(index.row());
    const std::vector<ChartPoint> points = columnPoints(m_owner.rows(), column);
    switch (role) {
    case TitleRole:
        return m_owner.columnTitle(column);
    case ValueCountRole:
        return static_cast<int>(points.size());
    case LastTextRole:
        return points.empty() ? QString() : m_owner.valueText(column, points.back().value);
    case FromTextRole:
        return points.empty() ? QString() : StickerHistoryViewModel::timeText(*points.front().row);
    case ToTextRole:
        return points.empty() ? QString() : StickerHistoryViewModel::timeText(*points.back().row);
    default:
        break;
    }
    double low = std::numeric_limits<double>::max();
    double high = std::numeric_limits<double>::lowest();
    for (const ChartPoint& point : points) {
        low = std::min(low, point.value);
        high = std::max(high, point.value);
    }
    if (role == MinTextRole) {
        return points.empty() ? QString() : m_owner.valueText(column, low);
    }
    if (role == MaxTextRole) {
        return points.empty() ? QString() : m_owner.valueText(column, high);
    }
    if (role != PointsRole) {
        return {};
    }
    return QVariant::fromValue(chartPoints(points, low, high));
}

void StickerHistorySeriesModel::reset() {
    beginResetModel();
    endResetModel();
    emit countChanged();
}

// ---- StickerHistoryViewModel --------------------------------------------------------------------

StickerHistoryViewModel::StickerHistoryViewModel(DeviceTabViewModel* tab, QString busyPage,
                                                 QObject* parent)
    : QObject(parent), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr),
      m_busyPage(std::move(busyPage)),
      // Qt parent ownership: this view model.
      m_table(new StickerHistoryTableModel(*this)),    // NOLINT(cppcoreguidelines-owning-memory)
      m_series(new StickerHistorySeriesModel(*this)) { // NOLINT(cppcoreguidelines-owning-memory)
    if (!m_sticker.isNull()) {
        connect(m_sticker, &StickerTabViewModel::changed, this, [this] {
            // Merge 2026-12-02: the tab chooses another device (ADR-0459 device bar): the history
            // of the previous STICKER goes, as the configuration form does.
            if (m_sticker->state() == StickerTabViewModel::Idle && !m_running &&
                !m_frames.empty()) {
                ++m_run;
                m_frames.clear();
                m_columns.clear();
                m_rows.clear();
                m_frameCount = 0;
                m_intervalS = 0;
                m_complete = false;
                m_status.clear();
                m_error = ErrorInfo();
                m_table->reset();
                m_series->reset();
            }
            emit changed();
        });
    }
    if (!m_tab.isNull()) {
        connect(m_tab, &DeviceTabViewModel::busyChanged, this, &StickerHistoryViewModel::changed);
    }
}

bool StickerHistoryViewModel::canStart() const {
    return !m_running && !m_sticker.isNull() && m_sticker->canRun() && !m_tab.isNull() &&
           !m_tab->isBusy();
}

double StickerHistoryViewModel::progress() const {
    if (m_frameCount == 0) {
        return -1.0;
    }
    return std::min(1.0, static_cast<double>(m_frames.size()) / m_frameCount);
}

QString StickerHistoryViewModel::progressText() const {
    if (!m_running) {
        return {};
    }
    const auto next = static_cast<qulonglong>(m_frames.size()) + 1;
    const QString page = m_frameCount > 0 ? tr("Reading page %1 of %2…").arg(next).arg(m_frameCount)
                                          : tr("Reading page %1…").arg(next);
    return tr("%1 Records so far: %2").arg(page).arg(m_rows.size());
}

QString StickerHistoryViewModel::timeText(const Row& row) {
    if (row.absolute) {
        return QDateTime::fromSecsSinceEpoch(row.time).toLocalTime().toString(
            QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    }
    return tr("+%1 s").arg(row.time);
}

QString StickerHistoryViewModel::valueText(std::size_t column, double value) const {
    if (column >= m_columns.size()) {
        return QString::number(value);
    }
    const formats::HistoryColumn& c = m_columns.at(column);
    const QString number = utf8(c.format(value));
    return c.unit.empty() ? number : QStringLiteral("%1 %2").arg(number, utf8(c.unit));
}

QString StickerHistoryViewModel::columnTitle(std::size_t column) const {
    if (column >= m_columns.size()) {
        return {};
    }
    const formats::HistoryColumn& c = m_columns.at(column);
    // The firmware's shell name ("temperature", "s1-temperature"), as the CSV header.
    const QString name = utf8(c.name);
    return c.unit.empty() ? name : QStringLiteral("%1 (%2)").arg(name, utf8(c.unit));
}

QStringList StickerHistoryViewModel::columnTitles() const {
    QStringList titles;
    for (std::size_t i = 0; i < m_columns.size(); ++i) {
        titles.append(columnTitle(i));
    }
    return titles;
}

QVariantList StickerHistoryViewModel::summaryRows() const {
    QVariantList rows;
    if (m_rows.empty()) {
        return rows;
    }
    const auto add = [&rows](const QString& label, const QString& value) {
        rows.append(
            QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("value"), value}});
    };
    add(tr("Records"), QString::number(m_rows.size()));
    add(tr("Pages"), QString::number(m_frames.size()));
    add(tr("Values per record"), QString::number(m_columns.size()));
    if (m_intervalS > 0) {
        add(tr("Interval"), tr("%1 s").arg(m_intervalS));
    }
    add(tr("Oldest"), timeText(m_rows.back()));
    add(tr("Newest"), timeText(m_rows.front()));
    add(tr("Clock"), m_rows.front().absolute
                         ? tr("Synchronised (local time)")
                         : tr("Not synchronised (seconds from the start of the buffer)"));
    return rows;
}

QString StickerHistoryViewModel::exportFileName() const {
    const QString serial = !m_sticker.isNull() ? m_sticker->serialText() : QString();
    return QStringLiteral("sticker-%1-history.csv")
        .arg(serial.isEmpty() ? QStringLiteral("unknown") : serial);
}

void StickerHistoryViewModel::start() {
    if (!canStart()) {
        return;
    }
    ++m_run;
    m_frames.clear();
    m_columns.clear();
    m_rows.clear();
    m_request = sticker::proto::ReqHistoryPage{};
    m_frameCount = 0;
    m_intervalS = 0;
    m_complete = false;
    m_running = true;
    m_status.clear();
    m_error = ErrorInfo();
    m_table->reset();
    m_series->reset();
    if (!m_tab.isNull()) {
        m_busy = true;
        m_tab->setBusy(m_busyPage, tr("Reading the history of the STICKER"),
                       tr("The history of the STICKER is being read. Stop it and close the tab?"),
                       [this] { cancel(); });
    }
    qCInfo(lcGui) << "STICKER history: reading";
    requestPage();
    emit changed();
}

void StickerHistoryViewModel::requestPage() {
    if (m_sticker.isNull()) {
        finish(false);
        return;
    }
    const sticker::proto::ReqHistoryPage request = m_request;
    const std::uint64_t run = m_run;
    const QPointer<StickerHistoryViewModel> self(this);
    const bool submitted = m_sticker->submit<sticker::proto::HistoryFrame>(
        QStringLiteral("history-page"),
        [request](sticker::StickerClient& client) { return client.historyPage(request); },
        [this, self, run](Result<sticker::proto::HistoryFrame> page) {
            if (self) {
                onPage(run, std::move(page));
            }
        });
    if (!submitted) {
        m_error = ErrorInfo(makeError(ErrorCode::NfcTagLost, "no STICKER session"));
        finish(false);
    }
}

void StickerHistoryViewModel::onPage(std::uint64_t run, Result<sticker::proto::HistoryFrame> page) {
    if (run != m_run || !m_running) {
        return; // a cancelled download: the page is dropped
    }
    if (!page) {
        qCInfo(lcGui) << "STICKER history: page failed:" << toQString(idOf(page.error().code));
        m_error = ErrorInfo(page.error());
        finish(false);
        return;
    }
    const std::optional<std::uint32_t> previous = m_request.startOrd;
    const bool more =
        page->hasMore.value_or(false) && page->nextOrd.has_value() && page->nextOrd != previous;
    m_request.startOrd = page->nextOrd;
    if (page->frameCount > 0) {
        m_frameCount = page->frameCount;
    }
    addFrame(formats::decodeHistoryFrame(*page));
    m_table->reset();
    m_series->reset();
    if (m_rows.size() >= sticker::maxHistoryRecords || m_frames.size() >= maxPages) {
        m_status = tr("Only the first %1 records are read.").arg(sticker::maxHistoryRecords);
        finish(!more);
        return;
    }
    if (more) {
        requestPage();
        emit changed();
        return;
    }
    finish(true);
}

void StickerHistoryViewModel::addFrame(formats::DecodedHistoryFrame frame) {
    if (frame.intervalS > 0) {
        m_intervalS = frame.intervalS;
    }
    // Merged columns: by entry and slot type, first seen first (as buildHistoryCsv).
    std::vector<std::optional<std::size_t>> map;
    for (const formats::HistoryColumn& column : frame.columns) {
        const auto it = std::ranges::find_if(m_columns, [&column](const auto& c) {
            return c.entry == column.entry && c.sensorType == column.sensorType;
        });
        if (it != m_columns.end()) {
            map.emplace_back(static_cast<std::size_t>(it - m_columns.begin()));
        } else if (m_columns.size() < maxColumns) {
            m_columns.push_back(column);
            map.emplace_back(m_columns.size() - 1);
        } else {
            map.emplace_back(std::nullopt);
        }
    }
    for (const formats::HistoryRecord& record : frame.records) {
        if (m_rows.size() >= sticker::maxHistoryRecords) {
            break;
        }
        Row row{.time = record.time, .absolute = frame.timeAbsolute, .values = {}};
        row.values.resize(m_columns.size());
        for (std::size_t i = 0; i < record.values.size() && i < map.size(); ++i) {
            if (const std::optional<std::size_t> target = map.at(i); target) {
                row.values.at(*target) = record.values.at(i);
            }
        }
        m_rows.push_back(std::move(row));
    }
    // Earlier rows get the columns that appeared later as absent values.
    for (Row& row : m_rows) {
        row.values.resize(m_columns.size());
    }
    std::ranges::stable_sort(m_rows, [](const Row& a, const Row& b) { return a.time > b.time; });
    m_frames.push_back(std::move(frame));
}

void StickerHistoryViewModel::cancel() {
    if (!m_running) {
        return;
    }
    qCInfo(lcGui) << "STICKER history: cancelled after" << m_frames.size() << "pages";
    ++m_run; // the page in flight is dropped
    m_status = tr("Stopped. The pages read so far are shown.");
    finish(false);
}

void StickerHistoryViewModel::finish(bool complete) {
    m_running = false;
    m_complete = complete;
    if (complete && m_status.isEmpty()) {
        m_status =
            m_rows.empty() ? tr("The STICKER has no history.") : tr("The whole history was read.");
    }
    clearBusy();
    emit changed();
}

void StickerHistoryViewModel::clearBusy() {
    if (m_busy && !m_tab.isNull()) {
        m_busy = false;
        m_tab->clearBusy(m_busyPage);
    }
}

bool StickerHistoryViewModel::exportCsv(const QUrl& url) {
    if (m_frames.empty()) {
        return false;
    }
    const QString path = files::localPath(url);
    if (const Status written = files::writeTextFile(path, formats::buildHistoryCsv(m_frames));
        !written) {
        m_error = ErrorInfo(written.error());
        emit changed();
        return false;
    }
    m_status = tr("History exported to %1.").arg(files::fileName(path));
    emit changed();
    return true;
}

void StickerHistoryViewModel::dismissError() {
    m_error = ErrorInfo();
    emit changed();
}

void StickerHistoryViewModel::retranslate() {
    m_table->reset();
    m_series->reset();
    emit changed();
}

} // namespace hwio::gui
