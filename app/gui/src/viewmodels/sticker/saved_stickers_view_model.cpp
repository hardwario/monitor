#include "viewmodels/sticker/saved_stickers_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/types.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_config_texts.h"
#include "viewmodels/sticker_database_service.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1String>
#include <QLoggingCategory>
#include <QModelIndex>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>
#include <QtTypes>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

QString utf8(const std::string& text) { return QString::fromStdString(text); }

// Case-insensitive (ASCII) order of UTF-8 text; sorting 100 000 rows stays fast.
bool lessNoCase(std::string_view a, std::string_view b) {
    return std::ranges::lexicographical_compare(a, b, [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) <
               std::tolower(static_cast<unsigned char>(y));
    });
}

bool equalNoCase(std::string_view a, std::string_view b) {
    return !lessNoCase(a, b) && !lessNoCase(b, a);
}

std::string joinTags(const std::vector<std::string>& tags) {
    std::string out;
    for (const std::string& tag : tags) {
        if (!out.empty()) {
            out += ", ";
        }
        out += tag;
    }
    return out;
}

// "Label: value; Label: value" of a change-log entry (only non-secret settings are logged).
QString changesText(const std::string& json) {
    const QJsonObject object = QJsonDocument::fromJson(QByteArray::fromStdString(json)).object();
    QStringList parts;
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        const sticker::Setting* setting = sticker::findSetting(it.key().toStdString());
        const QString label =
            setting != nullptr ? sticker_config_texts::settingLabel(*setting) : it.key();
        // A string, a number or a bool ("true" / "false").
        const QString text = it.value().toVariant().toString();
        parts.append(QStringLiteral("%1: %2").arg(label, text));
    }
    return parts.join(QStringLiteral("; "));
}

} // namespace

// ---- SavedStickerListModel ----------------------------------------------------------------------

SavedStickerListModel::SavedStickerListModel(SavedStickersViewModel& owner)
    : QAbstractListModel(&owner), m_owner(owner) {}

int SavedStickerListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_owner.rows().size());
}

QHash<int, QByteArray> SavedStickerListModel::roleNames() const {
    return {{SerialRole, "serial"},         {NameRole, "name"},         {TagsRole, "tags"},
            {FirmwareRole, "firmware"},     {LastSeenRole, "lastSeen"}, {KeyStateRole, "keyState"},
            {KeyStateIdRole, "keyStateId"}, {SelectedRole, "selected"}, {CurrentRole, "current"}};
}

QVariant SavedStickerListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const stickerdb::StickerSummary& s = m_owner.rows().at(static_cast<std::size_t>(index.row()));
    switch (role) {
    case SerialRole:
        return QString::number(s.serial);
    case NameRole:
        return utf8(s.name);
    case TagsRole:
        return utf8(joinTags(s.tags));
    case FirmwareRole:
        return utf8(s.firmware);
    case LastSeenRole:
        return SavedStickersViewModel::timeText(s.lastSeen);
    case KeyStateRole:
        return SavedStickersViewModel::keyStateText(s.keyState);
    case KeyStateIdRole:
        switch (s.keyState) {
        case stickerdb::KeyState::KeySaved:
            return QStringLiteral("saved");
        case stickerdb::KeyState::KeyChangeNotFinished:
            return QStringLiteral("unfinished");
        case stickerdb::KeyState::NoKey:
            break;
        }
        return QStringLiteral("none");
    case SelectedRole:
        return m_owner.isSelected(s.serial);
    case CurrentRole:
        return m_owner.isCurrent(s.serial);
    default:
        return {};
    }
}

void SavedStickerListModel::reset() {
    beginResetModel();
    endResetModel();
    emit countChanged();
}

void SavedStickerListModel::marksChanged() {
    if (rowCount() > 0) {
        emit dataChanged(index(0), index(rowCount() - 1), {SelectedRole, CurrentRole});
    }
}

// ---- SavedStickersViewModel ---------------------------------------------------------------------

SavedStickersViewModel::SavedStickersViewModel(StickerDatabaseService& database, QObject* parent)
    // Qt parent ownership: this view model.
    : QObject(parent), m_database(database),
      m_list(new SavedStickerListModel(*this)) { // NOLINT(cppcoreguidelines-owning-memory)
    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(searchDelay);
    connect(&m_searchTimer, &QTimer::timeout, this, &SavedStickersViewModel::load);
    m_reloadTimer.setSingleShot(true);
    m_reloadTimer.setInterval(reloadDelay);
    connect(&m_reloadTimer, &QTimer::timeout, this, &SavedStickersViewModel::load);
    // A change elsewhere (a read recorded, a batch, an import of another view): reload once the
    // page has been shown (the database is never opened just for this page's creation).
    connect(&m_database, &StickerDatabaseService::databaseChanged, this, [this] {
        if (m_loaded) {
            m_reloadTimer.start();
        }
    });
}

QString SavedStickersViewModel::keyStateText(stickerdb::KeyState state) {
    switch (state) {
    case stickerdb::KeyState::KeySaved:
        return tr("Key saved");
    case stickerdb::KeyState::KeyChangeNotFinished:
        return tr("Key change not finished");
    case stickerdb::KeyState::NoKey:
        break;
    }
    return tr("No key");
}

QString SavedStickersViewModel::timeText(const std::optional<stickerdb::TimePoint>& at) {
    if (!at) {
        return tr("Never");
    }
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(at->time_since_epoch()).count();
    return QDateTime::fromSecsSinceEpoch(seconds).toLocalTime().toString(
        QStringLiteral("yyyy-MM-dd HH:mm"));
}

void SavedStickersViewModel::setSearch(const QString& text) {
    const QString bounded = text.left(maxSearchLength);
    if (bounded != m_search) {
        m_search = bounded;
        m_searchTimer.start(); // a newer request supersedes the older one (m_generation)
        emit changed();
    }
}

QString SavedStickersViewModel::countText() const {
    if (!m_loaded) {
        return {};
    }
    const auto shown = static_cast<qulonglong>(m_rows.size());
    if (m_selected.isEmpty()) {
        return tr("Shown: %1").arg(shown);
    }
    return tr("Shown: %1 · selected: %2").arg(shown).arg(m_selected.size());
}

const stickerdb::StickerSummary* SavedStickersViewModel::row(std::uint32_t serial) const {
    const auto it = std::ranges::find(m_rows, serial, &stickerdb::StickerSummary::serial);
    return it == m_rows.end() ? nullptr : &*it;
}

QString SavedStickersViewModel::current() const {
    return m_current ? QString::number(*m_current) : QString();
}

QString SavedStickersViewModel::currentName() const {
    const stickerdb::StickerSummary* r = m_current ? row(*m_current) : nullptr;
    return r != nullptr ? utf8(r->name) : QString();
}

QString SavedStickersViewModel::currentTags() const {
    const stickerdb::StickerSummary* r = m_current ? row(*m_current) : nullptr;
    return r != nullptr ? utf8(joinTags(r->tags)) : QString();
}

void SavedStickersViewModel::refresh() { load(); }

void SavedStickersViewModel::load() {
    m_searchTimer.stop();
    m_reloadTimer.stop();
    const std::uint64_t generation = ++m_generation;
    m_loading = true;
    emit changed();
    m_database.list(stickerdb::ListQuery{.text = m_search.trimmed().toStdString(), .tag = {}}, this,
                    [this, generation](Result<std::vector<stickerdb::StickerSummary>> rows) {
                        if (generation != m_generation) {
                            return; // a newer request was posted
                        }
                        m_loading = false;
                        m_loaded = true;
                        if (!rows) {
                            setError(rows.error());
                            m_rows.clear();
                        } else {
                            m_rows = std::move(*rows);
                            sortRows();
                            QSet<std::uint32_t> kept;
                            for (const stickerdb::StickerSummary& s : m_rows) {
                                if (m_selected.contains(s.serial)) {
                                    kept.insert(s.serial);
                                }
                            }
                            m_selected = std::move(kept);
                        }
                        m_list->reset();
                        emit changed();
                        loadChangeLog();
                    });
}

void SavedStickersViewModel::sortRows() {
    const int column = m_sortColumn;
    const auto less = [column](const stickerdb::StickerSummary& a,
                               const stickerdb::StickerSummary& b) {
        switch (column) {
        case NameColumn:
            if (!equalNoCase(a.name, b.name)) {
                return lessNoCase(a.name, b.name);
            }
            break;
        case TagsColumn: {
            const std::string ta = joinTags(a.tags);
            const std::string tb = joinTags(b.tags);
            if (!equalNoCase(ta, tb)) {
                return lessNoCase(ta, tb);
            }
            break;
        }
        case FirmwareColumn:
            if (a.firmware != b.firmware) {
                return a.firmware < b.firmware;
            }
            break;
        case LastSeenColumn:
            if (a.lastSeen != b.lastSeen) {
                return a.lastSeen < b.lastSeen; // never seen first
            }
            break;
        case KeyStateColumn:
            if (a.keyState != b.keyState) {
                return a.keyState < b.keyState;
            }
            break;
        default:
            break;
        }
        return a.serial < b.serial;
    };
    if (m_sortAscending) {
        std::ranges::stable_sort(m_rows, less);
    } else {
        std::ranges::stable_sort(m_rows,
                                 [&less](const auto& a, const auto& b) { return less(b, a); });
    }
}

void SavedStickersViewModel::sortBy(int column) {
    if (column < NameColumn || column > KeyStateColumn) {
        return;
    }
    if (column == m_sortColumn) {
        m_sortAscending = !m_sortAscending;
    } else {
        m_sortColumn = column;
        m_sortAscending = true;
    }
    sortRows();
    m_list->reset();
    emit changed();
}

void SavedStickersViewModel::setCurrent(const QString& serial) {
    const std::optional<std::uint32_t> parsed = parseSerial(serial);
    if (parsed == m_current) {
        return;
    }
    m_current = parsed;
    m_list->marksChanged();
    emit changed();
    loadChangeLog();
}

void SavedStickersViewModel::toggleSelected(const QString& serial) {
    const std::optional<std::uint32_t> parsed = parseSerial(serial);
    if (!parsed || row(*parsed) == nullptr) {
        return;
    }
    if (!m_selected.remove(*parsed)) {
        m_selected.insert(*parsed);
    }
    m_list->marksChanged();
    emit changed();
}

void SavedStickersViewModel::selectAll() {
    for (const stickerdb::StickerSummary& s : m_rows) {
        m_selected.insert(s.serial);
    }
    m_list->marksChanged();
    emit changed();
}

void SavedStickersViewModel::clearSelection() {
    m_selected.clear();
    m_list->marksChanged();
    emit changed();
}

void SavedStickersViewModel::showSerial(const QString& serial) {
    const std::optional<std::uint32_t> parsed = parseSerial(serial);
    if (!parsed) {
        return;
    }
    m_search = QString::number(*parsed);
    m_current = parsed;
    m_selected.clear();
    setView(QStringLiteral("list"));
    load();
}

void SavedStickersViewModel::showList() {
    m_plan.reset();
    setView(QStringLiteral("list"));
}

void SavedStickersViewModel::setView(const QString& view) {
    if (view != m_view) {
        m_view = view;
        emit changed();
    }
}

void SavedStickersViewModel::dismissError() {
    m_errorSource.reset();
    m_error = ErrorInfo();
    emit changed();
}

void SavedStickersViewModel::setError(const Error& error) {
    qCWarning(lcGui).noquote() << "Saved STICKERs:" << toQString(idOf(error.code))
                               << toQString(error.detail);
    m_errorSource = error;
    m_error = ErrorInfo(error);
    emit changed();
}

QVariantMap SavedStickersViewModel::changeLogEntry(const stickerdb::LogEntry& entry) {
    QString text;
    const QString changes = changesText(entry.changesJson);
    if (!changes.isEmpty()) {
        text = entry.base ? tr("Configuration: %1").arg(changes) : tr("Changed: %1").arg(changes);
    }
    if (!entry.firmware.empty()) {
        const QString firmware = tr("Firmware %1").arg(utf8(entry.firmware));
        text = text.isEmpty() ? firmware : firmware + QStringLiteral(" · ") + text;
    }
    return QVariantMap{
        {QStringLiteral("when"), timeText(entry.at)},
        {QStringLiteral("kind"), entry.kind == "write" ? tr("Written by a batch") : tr("Read")},
        {QStringLiteral("text"), text}};
}

void SavedStickersViewModel::loadChangeLog() {
    const std::uint64_t generation = ++m_logGeneration;
    if (!m_current || row(*m_current) == nullptr) {
        const bool had = !m_changeLog.isEmpty() || m_changeLogLoading;
        m_changeLog.clear();
        m_changeLogLoading = false;
        if (had) {
            emit changed();
        }
        return;
    }
    m_changeLogLoading = true;
    m_database.changeLog(
        *m_current, this, [this, generation](Result<std::vector<stickerdb::LogEntry>> entries) {
            if (generation != m_logGeneration) {
                return;
            }
            m_changeLogLoading = false;
            m_changeLog.clear();
            if (!entries) {
                setError(entries.error());
                return;
            }
            // Newest first; at most stickerdb::maxLogEntriesPerSticker.
            for (const stickerdb::LogEntry& entry : std::views::reverse(*entries)) {
                m_changeLog.append(changeLogEntry(entry));
            }
            emit changed();
        });
    emit changed();
}

// ---- Add… ---------------------------------------------------------------------------------------

std::optional<std::uint32_t> SavedStickersViewModel::parseSerial(const QString& text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 10) {
        return std::nullopt;
    }
    for (const QChar c : trimmed) {
        if (!c.isDigit() || c.unicode() > 0x7F) {
            return std::nullopt;
        }
    }
    bool ok = false;
    const qulonglong value = trimmed.toULongLong(&ok);
    if (!ok || value == 0 || value > 0xFFFFFFFFULL) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

std::vector<std::string> SavedStickersViewModel::parseTags(const QString& text) {
    std::vector<std::string> tags;
    static const QRegularExpression separators(QStringLiteral("[,;]"));
    for (const QString& part : text.split(separators, Qt::SkipEmptyParts)) {
        const QString tag = part.trimmed();
        if (!tag.isEmpty()) {
            tags.push_back(tag.toStdString());
        }
    }
    return tags;
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString SavedStickersViewModel::serialError(const QString& text) const {
    if (text.trimmed().isEmpty()) {
        return tr("Enter the serial number of the STICKER.");
    }
    if (!parseSerial(text)) {
        return tr("A serial number is a whole number from 1 to 4294967295.");
    }
    return {};
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString SavedStickersViewModel::keyError(const QString& text, bool required) const {
    if (text.trimmed().isEmpty()) {
        return required ? tr("Enter the secret key.") : QString();
    }
    // Never quote the text: it is a key.
    const Result<crypto::SecretKey> key = crypto::SecretKey::fromHex(text.toStdString());
    if (!key) {
        return tr("A key is 32 hexadecimal digits (0-9, a-f).");
    }
    if (key->isZero()) {
        return tr("A key of zeros only is not allowed.");
    }
    return {};
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString SavedStickersViewModel::nameError(const QString& text) const {
    if (std::cmp_greater(text.trimmed().toUtf8().size(), stickerdb::maxNameLength)) {
        return tr("The name is too long.");
    }
    return {};
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString SavedStickersViewModel::tagsError(const QString& text) const {
    const std::vector<std::string> tags = parseTags(text);
    if (tags.size() > stickerdb::maxTagsPerSticker) {
        return tr("At most %1 tags.").arg(static_cast<qulonglong>(stickerdb::maxTagsPerSticker));
    }
    return {};
}

void SavedStickersViewModel::showAdd(const QString& serial) {
    const std::optional<std::uint32_t> parsed = parseSerial(serial);
    m_addSerial = parsed ? QString::number(*parsed) : QString();
    m_status.clear();
    setView(QStringLiteral("add"));
    emit changed();
    emit addFormOpened(m_addSerial);
}

bool SavedStickersViewModel::add(const QString& serial, const QString& name, const QString& tags,
                                 const QString& secretKey, const QString& vendorKey, bool replace) {
    const std::optional<std::uint32_t> parsed = parseSerial(serial);
    if (m_busy || !parsed || !keyError(secretKey, true).isEmpty() ||
        !keyError(vendorKey, false).isEmpty() || !nameError(name).isEmpty() ||
        !tagsError(tags).isEmpty()) {
        return false;
    }
    StickerDatabaseService::AddRequest request;
    request.serial = *parsed;
    request.name = name.trimmed().toStdString();
    request.tags = parseTags(tags);
    request.replaceKey = replace;
    if (Result<crypto::SecretKey> key = crypto::SecretKey::fromHex(secretKey.toStdString())) {
        request.secretKey = std::move(*key);
    }
    if (!vendorKey.trimmed().isEmpty()) {
        if (Result<crypto::SecretKey> key = crypto::SecretKey::fromHex(vendorKey.toStdString())) {
            request.vendorKey = std::move(*key);
        }
    }
    m_busy = true;
    m_status.clear();
    emit changed();
    const std::uint32_t target = *parsed;
    m_database.addSticker(std::move(request), this,
                          [this, target](Result<StickerDatabaseService::AddOutcome> outcome) {
                              m_busy = false;
                              if (!outcome) {
                                  setError(outcome.error());
                                  emit changed();
                                  return;
                              }
                              if (*outcome == StickerDatabaseService::AddOutcome::KeyExists) {
                                  emit changed();
                                  emit replaceKeyConfirmationNeeded(
                                      tr("Replace the saved key of STICKER %1?").arg(target));
                                  return;
                              }
                              qCInfo(lcGui) << "Saved STICKERs: saved" << target;
                              m_status = tr("Saved: STICKER %1.").arg(target);
                              m_current = target;
                              m_addSerial.clear();
                              emit added(); // the form clears its fields (the keys first)
                              setView(QStringLiteral("list"));
                              emit changed();
                              load();
                          });
    return true;
}

// ---- the current row ----------------------------------------------------------------------------

bool SavedStickersViewModel::rename(const QString& serial, const QString& name) {
    const std::optional<std::uint32_t> parsed = parseSerial(serial);
    if (!parsed || !nameError(name).isEmpty()) {
        return false;
    }
    const std::uint32_t target = *parsed;
    m_database.rename(target, name.trimmed().toStdString(), this,
                      [this, target](const Status& status) {
                          if (!status) {
                              setError(status.error());
                              return;
                          }
                          m_status = tr("Saved: STICKER %1.").arg(target);
                          emit changed();
                      });
    return true;
}

bool SavedStickersViewModel::setTags(const QString& serial, const QString& tags) {
    const std::optional<std::uint32_t> parsed = parseSerial(serial);
    if (!parsed || !tagsError(tags).isEmpty()) {
        return false;
    }
    const std::uint32_t target = *parsed;
    m_database.setTags(target, parseTags(tags), this, [this, target](const Status& status) {
        if (!status) {
            setError(status.error());
            return;
        }
        m_status = tr("Saved: STICKER %1.").arg(target);
        emit changed();
    });
    return true;
}

// ---- Delete… ------------------------------------------------------------------------------------

QString SavedStickersViewModel::deleteTitle() const {
    const auto count = static_cast<int>(m_selected.size());
    return tr("Delete %n saved STICKER(s)?", "", count);
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString SavedStickersViewModel::deleteText() const {
    return tr("Their keys are deleted too; without a key a STICKER cannot be configured over "
              "NFC. Export them first if you may need them.");
}

void SavedStickersViewModel::removeSelected() {
    if (m_selected.isEmpty() || m_busy) {
        return;
    }
    std::vector<std::uint32_t> serials(m_selected.cbegin(), m_selected.cend());
    std::ranges::sort(serials);
    m_busy = true;
    emit changed();
    m_database.remove(std::move(serials), this, [this](Result<std::size_t> removed) {
        m_busy = false;
        if (!removed) {
            setError(removed.error());
            return;
        }
        qCInfo(lcGui) << "Saved STICKERs: deleted" << *removed;
        m_status = tr("Deleted saved STICKERs: %1.").arg(static_cast<qulonglong>(*removed));
        if (m_current && m_selected.contains(*m_current)) {
            m_current.reset();
        }
        m_selected.clear();
        emit changed();
        load();
    });
}

// ---- Import… ------------------------------------------------------------------------------------

void SavedStickersViewModel::importFile(const QUrl& url) {
    if (m_busy || !url.isLocalFile()) {
        return;
    }
    const QString path = url.toLocalFile();
    m_importFile = QDir::toNativeSeparators(path);
    m_plan.reset();
    m_status.clear();
    m_busy = true;
    setView(QStringLiteral("import"));
    emit changed();
    m_database.planImport(std::filesystem::path(path.toStdU16String()), this,
                          [this](Result<std::shared_ptr<const stickerdb::ImportPlan>> plan) {
                              m_busy = false;
                              if (!plan) {
                                  setError(plan.error());
                                  return;
                              }
                              m_plan = std::move(*plan);
                              qCInfo(lcGui)
                                  << "Saved STICKERs: import review" << m_plan->counts().newRows
                                  << m_plan->counts().updated << m_plan->counts().skipped;
                              emit changed();
                          });
}

QString SavedStickersViewModel::importSummary() const {
    if (!m_plan) {
        return {};
    }
    const stickerdb::ImportCounts& c = m_plan->counts();
    return tr("New: %1 · Updated: %2 · Unchanged: %3 · Skipped: %4")
        .arg(static_cast<qulonglong>(c.newRows))
        .arg(static_cast<qulonglong>(c.updated))
        .arg(static_cast<qulonglong>(c.unchanged))
        .arg(static_cast<qulonglong>(c.skipped));
}

QStringList SavedStickersViewModel::importIssues() const {
    QStringList lines;
    if (!m_plan) {
        return lines;
    }
    const auto& issues = m_plan->issues();
    for (const stickerdb::ImportIssue& issue : issues) {
        if (std::cmp_greater_equal(lines.size(), maxImportLines)) {
            lines.append(
                tr("More lines: %1").arg(static_cast<qulonglong>(issues.size() - maxImportLines)));
            break;
        }
        const QString text =
            tr("Line %1: %2").arg(static_cast<qulonglong>(issue.line)).arg(utf8(issue.reason));
        lines.append(issue.skipped ? tr("%1 (skipped)").arg(text) : text);
    }
    return lines;
}

QStringList SavedStickersViewModel::importConflicts() const {
    QStringList lines;
    if (!m_plan) {
        return lines;
    }
    std::size_t total = 0;
    for (const stickerdb::ImportRow& r : m_plan->rows()) {
        if (!r.secretKeyConflict && !r.vendorKeyConflict) {
            continue;
        }
        ++total;
        if (std::cmp_less(lines.size(), maxImportLines)) {
            lines.append(
                r.name.empty()
                    ? tr("STICKER %1, line %2").arg(r.serial).arg(static_cast<qulonglong>(r.line))
                    : tr("STICKER %1 (%2), line %3")
                          .arg(r.serial)
                          .arg(utf8(r.name))
                          .arg(static_cast<qulonglong>(r.line)));
        }
    }
    if (total > maxImportLines) {
        lines.append(tr("More STICKERs: %1").arg(static_cast<qulonglong>(total - maxImportLines)));
    }
    return lines;
}

bool SavedStickersViewModel::importCanApply() const {
    return m_plan != nullptr && !m_busy &&
           (m_plan->counts().newRows > 0 || m_plan->counts().updated > 0);
}

void SavedStickersViewModel::applyImport(bool useFileKeys) {
    if (!importCanApply()) {
        return;
    }
    m_busy = true;
    emit changed();
    m_database.applyImport(m_plan,
                           useFileKeys ? stickerdb::KeyConflictChoice::UseFileKeys
                                       : stickerdb::KeyConflictChoice::KeepSavedKeys,
                           this, [this](Result<stickerdb::ImportResult> result) {
                               m_busy = false;
                               if (!result) {
                                   setError(result.error());
                                   return;
                               }
                               qCInfo(lcGui) << "Saved STICKERs: imported" << result->added
                                             << result->updated << result->keysChanged;
                               m_status = tr("Imported. New: %1 · updated: %2 · keys added or "
                                             "changed: %3")
                                              .arg(static_cast<qulonglong>(result->added))
                                              .arg(static_cast<qulonglong>(result->updated))
                                              .arg(static_cast<qulonglong>(result->keysChanged));
                               m_plan.reset();
                               setView(QStringLiteral("list"));
                               emit changed();
                               load();
                           });
}

// ---- Export… ------------------------------------------------------------------------------------

void SavedStickersViewModel::showExport() {
    m_exportSelection = !m_selected.isEmpty();
    m_status.clear();
    setView(QStringLiteral("export"));
    emit changed();
}

void SavedStickersViewModel::showExportWithKeys() {
    m_selected.clear();
    m_list->marksChanged();
    showExport();
    setExportWithKeys(true);
    // A complete key backup (the D12 reminder ends only when every saved key, vendor keys
    // included, was exported).
    setExportVendorKeys(true);
}

void SavedStickersViewModel::setExportWithKeys(bool on) {
    if (on != m_exportWithKeys) {
        m_exportWithKeys = on;
        if (!on) {
            m_exportVendorKeys = false; // vendor keys only with keys
        }
        emit changed();
    }
}

void SavedStickersViewModel::setExportVendorKeys(bool on) {
    if (on != m_exportVendorKeys && (!on || m_exportWithKeys)) {
        m_exportVendorKeys = on;
        emit changed();
    }
}

void SavedStickersViewModel::setExportTags(bool on) {
    if (on != m_exportTags) {
        m_exportTags = on;
        emit changed();
    }
}

void SavedStickersViewModel::setExportSelection(bool on) {
    if (on != m_exportSelection && (!on || !m_selected.isEmpty())) {
        m_exportSelection = on;
        emit changed();
    }
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString SavedStickersViewModel::exportFileName() const {
    return QStringLiteral("saved-stickers-%1.csv")
        .arg(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
}

void SavedStickersViewModel::exportTo(const QUrl& url) {
    if (m_busy || !url.isLocalFile()) {
        return;
    }
    const QString path = url.toLocalFile();
    stickerdb::ExportOptions options;
    options.withKeys = m_exportWithKeys;
    options.vendorKeys = m_exportWithKeys && m_exportVendorKeys;
    options.tags = m_exportTags;
    if (m_exportSelection && !m_selected.isEmpty()) {
        std::vector<std::uint32_t> serials(m_selected.cbegin(), m_selected.cend());
        std::ranges::sort(serials);
        options.serials = std::move(serials);
    }
    m_busy = true;
    emit changed();
    const QString shown = QDir::toNativeSeparators(path);
    m_database.exportCsv(std::filesystem::path(path.toStdU16String()), std::move(options), this,
                         [this, shown](Result<stickerdb::ExportResult> result) {
                             m_busy = false;
                             if (!result) {
                                 setError(result.error());
                                 return;
                             }
                             qCInfo(lcGui) << "Saved STICKERs: exported" << result->rows
                                           << "with a key:" << result->withSecretKey;
                             m_status = tr("Exported STICKERs: %1 (with a secret key: %2). "
                                           "File: %3")
                                            .arg(static_cast<qulonglong>(result->rows))
                                            .arg(static_cast<qulonglong>(result->withSecretKey))
                                            .arg(shown);
                             setView(QStringLiteral("list"));
                             emit changed();
                         });
}

void SavedStickersViewModel::retranslate() {
    if (m_errorSource) {
        m_error = ErrorInfo(*m_errorSource);
    }
    m_list->reset();
    loadChangeLog();
    emit changed();
}

} // namespace hwio::gui
