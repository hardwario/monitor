// CSV import (plan → review → apply) and export of saved STICKERs (plan 0068, ADR-0467).

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/owner_only.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/types.h"
#include "sql.h"
#include "text_rules.h"
#include "worker.h"
#include "worker_util.h"

#include <QCoreApplication>
#include <QIODevice>
#include <QSaveFile>
#include <QSqlQuery>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#include <QtTranslation>
#include <QtTypes>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::stickerdb {

// Access to the private parts of ImportPlan for the Worker.
class ImportAccess {
public:
    static ImportCounts& counts(ImportPlan& plan) { return plan.m_counts; }
    static std::vector<ImportRow>& rows(ImportPlan& plan) { return plan.m_rows; }
    static std::vector<ImportIssue>& issues(ImportPlan& plan) { return plan.m_issues; }
    static std::vector<sticker::DeviceKeys>& keys(ImportPlan& plan) { return plan.m_keys; }
    static const std::vector<sticker::DeviceKeys>& keys(const ImportPlan& plan) {
        return plan.m_keys;
    }
};

ImportPlan::ImportPlan() = default;
ImportPlan::~ImportPlan() = default;
ImportPlan::ImportPlan(ImportPlan&&) noexcept = default;
ImportPlan& ImportPlan::operator=(ImportPlan&&) noexcept = default;

namespace {

constexpr std::string_view colSecret = "secret_key";
constexpr std::string_view colPrevious = "previous_secret_key";
constexpr std::string_view colVendor = "vendor_key";
constexpr std::string_view bom = "\xEF\xBB\xBF";

Error importInvalid(const std::string& cause) {
    Error error = makeError(ErrorCode::StickerDbImportInvalid);
    if (!cause.empty()) {
        // The line and reason as KeyStore words them (already translated).
        setUntranslatedText(error, ErrorText::Cause, cause);
    }
    return error;
}

std::string trimmed(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

// The KeyStore rule: decimal 1..4294967295.
std::optional<std::uint32_t> parseSerial(std::string_view text) {
    if (text.empty() || text.size() > 10) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = (value * 10) + static_cast<std::uint64_t>(c - '0');
    }
    if (value == 0 || value > 0xFFFFFFFFULL) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

struct SerialLine {
    std::uint32_t serial = 0;
    std::size_t line = 0;
};

// The serials of the file in order with their lines (the first row of a serial), read with the
// same CSV decoder as KeyStore::parse.
Result<std::vector<SerialLine>> serialsInOrder(std::string_view text) {
    if (text.starts_with(bom)) {
        text.remove_prefix(bom.size());
    }
    auto records = sticker::formats::decodeCsv(text, sticker::KeyStore::maxRows + 1 +
                                                         (sticker::KeyStore::maxRows / 2));
    if (!records) {
        return std::unexpected(importInvalid(records.error().message));
    }
    std::vector<SerialLine> out;
    std::set<std::uint32_t> seen;
    std::optional<std::size_t> serialColumn;
    bool headerSeen = false;
    for (sticker::formats::CsvRecord& record : *records) {
        if (sticker::formats::isBlankRecord(record.fields)) {
            continue;
        }
        if (!headerSeen) {
            headerSeen = true;
            for (std::size_t col = 0; col < record.fields.size(); ++col) {
                if (lower(trimmed(record.fields[col])) == "serial") {
                    serialColumn = col;
                    break;
                }
            }
        } else if (serialColumn && *serialColumn < record.fields.size()) {
            const auto serial = parseSerial(trimmed(record.fields[*serialColumn]));
            if (serial && seen.insert(*serial).second) {
                out.push_back(SerialLine{.serial = *serial, .line = record.line});
            }
        }
        for (std::string& field : record.fields) {
            util::wipe(field);
        }
    }
    return out;
}

ImportIssue issue(std::size_t line, const QString& reason) {
    return ImportIssue{.line = line, .reason = reason.toStdString(), .skipped = false};
}

void addWarnings(ImportPlan& plan, std::span<const sticker::KeyStoreWarning> warnings) {
    for (const sticker::KeyStoreWarning& warning : warnings) {
        const bool skipped = warning.kind == sticker::KeyStoreWarningKind::InvalidSerial ||
                             warning.kind == sticker::KeyStoreWarningKind::DuplicateSerial;
        ImportAccess::issues(plan).push_back(
            ImportIssue{.line = warning.line, .reason = warning.reason, .skipped = skipped});
        if (skipped) {
            ++ImportAccess::counts(plan).skipped;
        }
    }
}

bool hasKeys(const sticker::DeviceKeys& keys) {
    return keys.secretKey || keys.vendorKey || keys.previousSecretKey;
}

// The name and tags the file may set: an invalid name or too many tags are dropped with an issue.
void boundImportedText(ImportPlan& plan, std::size_t line, sticker::DeviceKeys& keys) {
    if (auto name = text::normalizeName(keys.name)) {
        keys.name = std::move(*name);
    } else {
        ImportAccess::issues(plan).push_back(
            issue(line, QCoreApplication::translate("hwio::stickerdb",
                                                    "The name of serial %1 is too long or contains "
                                                    "control characters; it is not imported.")
                            .arg(keys.serial)));
        keys.name.clear();
    }
    if (keys.tags.size() > maxTagsPerSticker) {
        ImportAccess::issues(plan).push_back(
            issue(line, QCoreApplication::translate(
                            "hwio::stickerdb",
                            "Serial %1 has more than %2 tags; its tags are not imported.")
                            .arg(keys.serial)
                            .arg(maxTagsPerSticker)));
        keys.tags.clear();
    }
}

// The Manager's headers (buildSavedStickersCsv / ...WithVendorKey): serial,name,secret_key
// [,vendor_key][,tags]; Monitor's previous_secret_key last, only with keys and only when an
// exported row has an unfinished key change. Without keys the secret_key cells stay empty.
std::vector<std::string> exportHeader(const ExportOptions& options, bool previousColumn) {
    std::vector<std::string> header{"serial", "name", "secret_key"};
    if (options.withKeys && options.vendorKeys) {
        header.emplace_back("vendor_key");
    }
    if (options.tags) {
        header.emplace_back("tags");
    }
    if (previousColumn) {
        header.emplace_back("previous_secret_key");
    }
    return header;
}

void wipeTable(std::vector<std::vector<std::string>>& table) {
    for (auto& cells : table) {
        for (std::string& cell : cells) {
            util::wipe(cell);
        }
    }
}

} // namespace

// ---- import ---------------------------------------------------------------------------------

Result<ImportKeyAction>
Worker::compareImportedKey(std::uint32_t serial, std::string_view column,
                           const std::optional<crypto::SecretKey>& file,
                           const std::optional<std::vector<std::byte>>& stored) {
    if (!file) {
        return ImportKeyAction::None;
    }
    if (!stored) {
        return ImportKeyAction::Add;
    }
    auto current = loadKey(serial, column, stored);
    if (!current) {
        return std::unexpected(std::move(current).error());
    }
    const std::optional<crypto::SecretKey>& saved = *current;
    if (!saved) {
        return ImportKeyAction::Add;
    }
    return saved->equals(*file) ? ImportKeyAction::Same : ImportKeyAction::Conflict;
}

Result<bool> Worker::reviewExistingRow(ImportPlan& plan, ImportRow& row,
                                       const sticker::DeviceKeys& keys, const util::KeyRow& saved) {
    bool changes = !keys.name.empty() && keys.name != saved.name;
    auto savedTags = tagsOf(row.serial);
    if (!savedTags) {
        return std::unexpected(std::move(savedTags).error());
    }
    const auto united = text::uniteTags(*savedTags, keys.tags);
    if (united.size() > maxTagsPerSticker) {
        ImportAccess::issues(plan).push_back(issue(
            row.line, QCoreApplication::translate("hwio::stickerdb",
                                                  "Serial %1 would have more than %2 tags; the "
                                                  "file's tags are not added.")
                          .arg(row.serial)
                          .arg(maxTagsPerSticker)));
    } else {
        changes = changes || united != *savedTags;
    }
    auto secret = compareImportedKey(row.serial, colSecret, keys.secretKey, saved.secretKey);
    if (!secret) {
        return std::unexpected(std::move(secret).error());
    }
    auto vendor = compareImportedKey(row.serial, colVendor, keys.vendorKey, saved.vendorKey);
    if (!vendor) {
        return std::unexpected(std::move(vendor).error());
    }
    const bool keyChanges = *secret == ImportKeyAction::Add || *vendor == ImportKeyAction::Add ||
                            *secret == ImportKeyAction::Conflict ||
                            *vendor == ImportKeyAction::Conflict;
    row.keyChangeNotFinished = saved.previousSecretKey.has_value();
    if (row.keyChangeNotFinished) {
        if (keyChanges) {
            ImportAccess::issues(plan).push_back(
                issue(row.line, QCoreApplication::translate("hwio::stickerdb",
                                                            "A key change of serial %1 is not "
                                                            "finished; its saved keys are kept.")
                                    .arg(row.serial)));
        }
        return changes;
    }
    row.secretKeyConflict = *secret == ImportKeyAction::Conflict;
    row.vendorKeyConflict = *vendor == ImportKeyAction::Conflict;
    if (row.secretKeyConflict || row.vendorKeyConflict) {
        ++ImportAccess::counts(plan).keyConflicts;
    }
    return changes || keyChanges;
}

Status Worker::planImportRow(ImportPlan& plan, std::uint32_t serial, std::size_t line,
                             sticker::DeviceKeys keys) {
    boundImportedText(plan, line, keys);
    ImportRow row;
    row.serial = serial;
    row.line = line;
    row.name = keys.name;
    row.hasSecretKey = keys.secretKey.has_value();
    row.hasVendorKey = keys.vendorKey.has_value();
    auto saved = util::readKeyRow(db(), serial);
    if (!saved) {
        return std::unexpected(std::move(saved).error());
    }
    ImportCounts& counts = ImportAccess::counts(plan);
    if (!saved->exists) {
        row.kind = ImportRowKind::New;
        ++counts.newRows;
    } else {
        auto changes = reviewExistingRow(plan, row, keys, *saved);
        if (!changes) {
            return std::unexpected(std::move(changes).error());
        }
        row.kind = *changes ? ImportRowKind::Updated : ImportRowKind::Unchanged;
        ++(*changes ? counts.updated : counts.unchanged);
    }
    ImportAccess::rows(plan).push_back(std::move(row));
    ImportAccess::keys(plan).push_back(std::move(keys));
    return {};
}

Result<std::shared_ptr<const ImportPlan>> Worker::planImport(const std::string& text) {
    if (text.size() > maxImportFileSize) {
        return std::unexpected(importInvalid(
            QCoreApplication::translate("hwio::stickerdb", "The file is larger than 16 MiB.")
                .toStdString()));
    }
    auto store = sticker::KeyStore::parse(text);
    if (!store) {
        return std::unexpected(importInvalid(store.error().cause));
    }
    auto order = serialsInOrder(text);
    if (!order) {
        return std::unexpected(std::move(order).error());
    }
    ImportPlan plan;
    addWarnings(plan, store->warnings());
    std::vector<std::pair<SerialLine, sticker::DeviceKeys>> entries;
    bool fileHasKeys = false;
    for (const SerialLine& at : *order) {
        if (auto keys = store->find(at.serial)) {
            fileHasKeys = fileHasKeys || hasKeys(*keys);
            entries.emplace_back(at, std::move(*keys));
        }
    }
    if (fileHasKeys) {
        if (auto master = masterKey(); !master) {
            return std::unexpected(std::move(master).error());
        }
    }
    for (auto& [at, keys] : entries) {
        if (auto done = planImportRow(plan, at.serial, at.line, std::move(keys)); !done) {
            return std::unexpected(std::move(done).error());
        }
    }
    return std::make_shared<const ImportPlan>(std::move(plan));
}

Result<bool> Worker::insertImported(const sticker::DeviceKeys& file) {
    if (auto done = insertRow(file.serial, file.name, BoundCheck::Done); !done) {
        return std::unexpected(std::move(done).error());
    }
    if (auto done = replaceTags(file.serial, file.tags); !done) {
        return std::unexpected(std::move(done).error());
    }
    bool keysChanged = false;
    // The previous key only comes with a secret key (an unfinished key change of an export).
    for (const auto& [column, key] :
         {std::pair{colSecret, &file.secretKey}, std::pair{colVendor, &file.vendorKey},
          std::pair{colPrevious, file.secretKey ? &file.previousSecretKey : nullptr}}) {
        if (key == nullptr || !*key) {
            continue;
        }
        if (auto done = storeKey(file.serial, column, &**key); !done) {
            return std::unexpected(std::move(done).error());
        }
        keysChanged = true;
    }
    return keysChanged;
}

Result<bool> Worker::mergeImportedSecret(const sticker::DeviceKeys& file, const util::KeyRow& saved,
                                         KeyConflictChoice choice) {
    if (!file.secretKey) {
        return false;
    }
    auto current = loadKey(file.serial, colSecret, saved.secretKey);
    if (!current) {
        return std::unexpected(std::move(current).error());
    }
    if (*current &&
        ((*current)->equals(*file.secretKey) || choice == KeyConflictChoice::KeepSavedKeys)) {
        return false;
    }
    if (*current) {
        // D13: the replaced key is kept as the previous key.
        if (auto done = storeKey(file.serial, colPrevious, &**current); !done) {
            return std::unexpected(std::move(done).error());
        }
    }
    if (auto done = storeKey(file.serial, colSecret, &*file.secretKey); !done) {
        return std::unexpected(std::move(done).error());
    }
    return true;
}

Result<bool> Worker::mergeImportedVendor(const sticker::DeviceKeys& file, const util::KeyRow& saved,
                                         KeyConflictChoice choice) {
    if (!file.vendorKey) {
        return false;
    }
    auto current = loadKey(file.serial, colVendor, saved.vendorKey);
    if (!current) {
        return std::unexpected(std::move(current).error());
    }
    if (*current &&
        ((*current)->equals(*file.vendorKey) || choice == KeyConflictChoice::KeepSavedKeys)) {
        return false;
    }
    if (auto done = storeKey(file.serial, colVendor, &*file.vendorKey); !done) {
        return std::unexpected(std::move(done).error());
    }
    return true;
}

Result<Worker::ImportOutcome> Worker::updateImported(const sticker::DeviceKeys& file,
                                                     const util::KeyRow& saved,
                                                     KeyConflictChoice choice) {
    ImportOutcome outcome;
    if (!file.name.empty() && file.name != saved.name) {
        auto renamed =
            sql::run(db(), QStringLiteral("UPDATE sticker SET name = ? WHERE serial = ?"),
                     {util::text(file.name), static_cast<qlonglong>(file.serial)});
        if (!renamed) {
            return std::unexpected(std::move(renamed).error());
        }
        outcome.changed = true;
    }
    auto savedTags = tagsOf(file.serial);
    if (!savedTags) {
        return std::unexpected(std::move(savedTags).error());
    }
    const auto united = text::uniteTags(*savedTags, file.tags);
    if (united.size() <= maxTagsPerSticker && united != *savedTags) {
        if (auto done = replaceTags(file.serial, united); !done) {
            return std::unexpected(std::move(done).error());
        }
        outcome.changed = true;
    }
    if (saved.previousSecretKey) {
        return outcome; // an unfinished key change keeps its keys (ADR-0344 ordering)
    }
    auto secret = mergeImportedSecret(file, saved, choice);
    if (!secret) {
        return std::unexpected(std::move(secret).error());
    }
    auto vendor = mergeImportedVendor(file, saved, choice);
    if (!vendor) {
        return std::unexpected(std::move(vendor).error());
    }
    outcome.keysChanged = *secret || *vendor;
    return outcome;
}

Status Worker::checkImportBound(const std::vector<sticker::DeviceKeys>& keys) {
    auto count = stickerCount();
    if (!count) {
        return std::unexpected(std::move(count).error());
    }
    std::size_t newRows = 0;
    for (const sticker::DeviceKeys& file : keys) {
        auto present = exists(file.serial);
        if (!present) {
            return std::unexpected(std::move(present).error());
        }
        newRows += *present ? 0 : 1;
    }
    if (*count + newRows > maxStickers) {
        return std::unexpected(
            importInvalid(QCoreApplication::translate(
                              "hwio::stickerdb", "The database would have more than %1 STICKERs.")
                              .arg(maxStickers)
                              .toStdString()));
    }
    return {};
}

Status Worker::applyImportRow(const sticker::DeviceKeys& file, KeyConflictChoice choice,
                              ImportResult& result) {
    auto saved = util::readKeyRow(db(), file.serial);
    if (!saved) {
        return std::unexpected(std::move(saved).error());
    }
    if (!saved->exists) {
        auto keysChanged = insertImported(file);
        if (!keysChanged) {
            return std::unexpected(std::move(keysChanged).error());
        }
        ++result.added;
        result.keysChanged += *keysChanged ? 1 : 0;
        return {};
    }
    auto updated = updateImported(file, *saved, choice);
    if (!updated) {
        return std::unexpected(std::move(updated).error());
    }
    result.updated += (updated->changed || updated->keysChanged) ? 1 : 0;
    result.keysChanged += updated->keysChanged ? 1 : 0;
    return {};
}

Result<ImportResult> Worker::applyImport(const ImportPlan& plan, KeyConflictChoice choice) {
    const auto& keys = ImportAccess::keys(plan);
    if (std::ranges::any_of(keys, hasKeys)) {
        if (auto master = masterKey(); !master) {
            return std::unexpected(std::move(master).error());
        }
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    if (auto bounded = checkImportBound(keys); !bounded) {
        return std::unexpected(std::move(bounded).error());
    }
    ImportResult result;
    for (const sticker::DeviceKeys& file : keys) {
        if (auto applied = applyImportRow(file, choice, result); !applied) {
            return std::unexpected(std::move(applied).error());
        }
    }
    if (auto done = addKeysChanged(result.keysChanged); !done) {
        return std::unexpected(std::move(done).error());
    }
    if (auto committed = tx->commit(); !committed) {
        return std::unexpected(std::move(committed).error());
    }
    return result;
}

// ---- export ---------------------------------------------------------------------------------

Result<std::string> Worker::exportedKey(std::uint32_t serial, std::string_view column,
                                        const std::optional<std::vector<std::byte>>& stored) {
    auto key = loadKey(serial, column, stored);
    if (!key) {
        return std::unexpected(std::move(key).error());
    }
    return *key ? (*key)->toHexForStorage() : std::string();
}

Status Worker::markCompleteKeyBackup() {
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    if (auto done = setMeta("last_export_with_keys", std::to_string(util::toMs(now()))); !done) {
        return done;
    }
    if (auto done = setMeta("keys_changed_since", "0"); !done) {
        return done;
    }
    return tx->commit();
}

Result<Worker::ExportRows> Worker::loadExportRows(const ExportOptions& options) {
    std::optional<std::set<std::uint32_t>> selection;
    if (options.serials) {
        selection.emplace(options.serials->begin(), options.serials->end());
    }
    auto query = sql::run(db(), QStringLiteral("SELECT serial, name, secret_key, "
                                               "previous_secret_key, vendor_key FROM sticker "
                                               "ORDER BY serial"));
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    ExportRows out;
    while (query->next()) {
        ExportRow row{.serial = static_cast<std::uint32_t>(query->value(0).toLongLong()),
                      .name = query->value(1).toString().toStdString(),
                      .secret = util::fromBlob(query->value(2)),
                      .previous = util::fromBlob(query->value(3)),
                      .vendor = util::fromBlob(query->value(4))};
        out.savedSecrets += row.secret ? 1 : 0;
        out.savedVendors += row.vendor ? 1 : 0;
        if (selection && !selection->contains(row.serial)) {
            continue;
        }
        out.anyPrevious = out.anyPrevious || row.previous.has_value();
        out.anyKey = out.anyKey || row.secret || row.previous || row.vendor;
        out.rows.push_back(std::move(row));
    }
    return out;
}

Result<std::vector<std::string>> Worker::exportCells(const ExportRow& row,
                                                     const ExportOptions& options,
                                                     bool previousColumn,
                                                     const std::vector<std::string>& tags) {
    std::vector<std::string> cells{std::to_string(row.serial), row.name};
    const auto add = [&](std::string_view column,
                         const std::optional<std::vector<std::byte>>& stored) -> Status {
        auto hex = exportedKey(row.serial, column, stored);
        if (!hex) {
            return std::unexpected(std::move(hex).error());
        }
        cells.push_back(std::move(*hex));
        return {};
    };
    Status done = options.withKeys ? add(colSecret, row.secret) : Status{};
    if (!options.withKeys) {
        cells.emplace_back();
    }
    if (done && options.withKeys && options.vendorKeys) {
        done = add(colVendor, row.vendor);
    }
    if (done && options.tags) {
        cells.push_back(text::joinTags(text::normalizeTags(tags)));
    }
    if (done && previousColumn) {
        done = add(colPrevious, row.previous);
    }
    if (!done) {
        for (std::string& cell : cells) {
            util::wipe(cell);
        }
        return std::unexpected(std::move(done).error());
    }
    return cells;
}

Result<ExportResult> Worker::exportCsv(const std::filesystem::path& path,
                                       const ExportOptions& options) {
    auto loaded = loadExportRows(options);
    if (!loaded) {
        return std::unexpected(std::move(loaded).error());
    }
    const bool withVendor = options.withKeys && options.vendorKeys;
    const bool previousColumn = options.withKeys && loaded->anyPrevious;
    if (options.withKeys && loaded->anyKey) {
        if (auto master = masterKey(); !master) {
            return std::unexpected(std::move(master).error());
        }
    }
    auto tags =
        options.tags ? tagsBySerial() : Result<std::map<std::uint32_t, std::vector<std::string>>>();
    if (!tags) {
        return std::unexpected(std::move(tags).error());
    }
    std::vector<std::vector<std::string>> table{exportHeader(options, previousColumn)};
    ExportResult result;
    std::size_t exportedVendors = 0;
    for (const ExportRow& row : loaded->rows) {
        auto cells = exportCells(row, options, previousColumn, (*tags)[row.serial]);
        if (!cells) {
            wipeTable(table);
            return std::unexpected(std::move(cells).error());
        }
        table.push_back(std::move(*cells));
        result.withSecretKey += (options.withKeys && row.secret) ? 1 : 0;
        exportedVendors += (withVendor && row.vendor) ? 1 : 0;
    }
    result.rows = loaded->rows.size();
    std::string text = sticker::formats::encodeCsv(table);
    wipeTable(table);
    const Status written = writeExportFile(path, text);
    util::wipe(text);
    if (!written) {
        return std::unexpected(written.error());
    }
    // ADR-0467: the reminder counts from the last export that holds every saved key.
    result.completeKeyBackup =
        options.withKeys && result.withSecretKey == loaded->savedSecrets &&
        (loaded->savedVendors == 0 || exportedVendors == loaded->savedVendors);
    if (result.completeKeyBackup) {
        if (auto done = markCompleteKeyBackup(); !done) {
            return std::unexpected(std::move(done).error());
        }
    }
    return result;
}

Result<std::map<std::uint32_t, std::vector<std::string>>> Worker::tagsBySerial() {
    auto rows = sql::run(db(), QStringLiteral("SELECT serial, tag FROM tag"));
    if (!rows) {
        return std::unexpected(std::move(rows).error());
    }
    std::map<std::uint32_t, std::vector<std::string>> out;
    while (rows->next()) {
        out[static_cast<std::uint32_t>(rows->value(0).toLongLong())].push_back(
            rows->value(1).toString().toStdString());
    }
    return out;
}

Status Worker::writeExportFile(const std::filesystem::path& path, std::string_view text) {
    QSaveFile file(QString::fromStdU16String(path.u16string()));
    file.setDirectWriteFallback(false);
    bool written = file.open(QIODevice::WriteOnly);
    if (written) {
        restrictToOwner(file); // with keys it holds them in plain text
        written = file.write(text.data(), static_cast<qint64>(text.size())) ==
                      static_cast<qint64>(text.size()) &&
                  file.commit();
    }
    if (!written) {
        return std::unexpected(
            makeError(ErrorCode::IoWriteFailed,
                      path.filename().string() + ": " + file.errorString().toStdString()));
    }
    return {};
}

} // namespace hwio::stickerdb
