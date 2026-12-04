// CSV import (plan → review → apply) and export of saved STICKERs (plan 0068, ADR-0467).

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/owner_only.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/formats/csv.h"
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
#include <QVariant>
#include <QtTranslation>
#include <QtTypes>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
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

// What importing one file row into an existing saved row would change.
enum class KeyAction : std::uint8_t { None, Add, Same, Conflict };

} // namespace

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
    auto& issues = ImportAccess::issues(plan);
    auto& counts = ImportAccess::counts(plan);
    for (const sticker::KeyStoreWarning& warning : store->warnings()) {
        const bool skipped = warning.kind == sticker::KeyStoreWarningKind::InvalidSerial ||
                             warning.kind == sticker::KeyStoreWarningKind::DuplicateSerial;
        issues.push_back(
            ImportIssue{.line = warning.line, .reason = warning.reason, .skipped = skipped});
        if (skipped) {
            ++counts.skipped;
        }
    }
    bool fileHasKeys = false;
    std::vector<std::pair<SerialLine, sticker::DeviceKeys>> entries;
    for (const SerialLine& at : *order) {
        auto keys = store->find(at.serial);
        if (!keys) {
            continue;
        }
        fileHasKeys = fileHasKeys || keys->secretKey || keys->vendorKey || keys->previousSecretKey;
        entries.emplace_back(at, std::move(*keys));
    }
    if (fileHasKeys) {
        if (auto master = masterKey(); !master) {
            return std::unexpected(std::move(master).error());
        }
    }
    for (auto& [at, keys] : entries) {
        ImportRow row;
        row.serial = at.serial;
        row.line = at.line;
        if (auto name = text::normalizeName(keys.name)) {
            keys.name = std::move(*name);
        } else {
            issues.push_back(ImportIssue{
                .line = at.line,
                .reason = QCoreApplication::translate(
                              "hwio::stickerdb",
                              "The name of serial %1 is too long or contains control characters; "
                              "it is not imported.")
                              .arg(at.serial)
                              .toStdString(),
                .skipped = false});
            keys.name.clear();
        }
        row.name = keys.name;
        row.hasSecretKey = keys.secretKey.has_value();
        row.hasVendorKey = keys.vendorKey.has_value();
        auto saved = util::readKeyRow(db(), at.serial);
        if (!saved) {
            return std::unexpected(std::move(saved).error());
        }
        if (keys.tags.size() > maxTagsPerSticker) {
            issues.push_back(ImportIssue{
                .line = at.line,
                .reason = QCoreApplication::translate(
                              "hwio::stickerdb",
                              "Serial %1 has more than %2 tags; its tags are not imported.")
                              .arg(at.serial)
                              .arg(maxTagsPerSticker)
                              .toStdString(),
                .skipped = false});
            keys.tags.clear();
        }
        if (!saved->exists) {
            row.kind = ImportRowKind::New;
            ++counts.newRows;
        } else {
            bool changes = !keys.name.empty() && keys.name != saved->name;
            auto savedTags = tagsOf(at.serial);
            if (!savedTags) {
                return std::unexpected(std::move(savedTags).error());
            }
            const auto united = text::uniteTags(*savedTags, keys.tags);
            if (united.size() > maxTagsPerSticker) {
                issues.push_back(ImportIssue{
                    .line = at.line,
                    .reason = QCoreApplication::translate(
                                  "hwio::stickerdb",
                                  "Serial %1 would have more than %2 tags; the file's tags are "
                                  "not added.")
                                  .arg(at.serial)
                                  .arg(maxTagsPerSticker)
                                  .toStdString(),
                    .skipped = false});
            } else if (united != *savedTags) {
                changes = true;
            }
            row.keyChangeNotFinished = saved->previousSecretKey.has_value();
            const auto compare =
                [&](std::string_view column, const std::optional<crypto::SecretKey>& file,
                    const std::optional<std::vector<std::byte>>& stored) -> Result<KeyAction> {
                if (!file) {
                    return KeyAction::None;
                }
                if (!stored) {
                    return KeyAction::Add;
                }
                auto current = loadKey(at.serial, column, stored);
                if (!current) {
                    return std::unexpected(std::move(current).error());
                }
                return (*current)->equals(*file) ? KeyAction::Same : KeyAction::Conflict;
            };
            auto secret = compare(colSecret, keys.secretKey, saved->secretKey);
            if (!secret) {
                return std::unexpected(std::move(secret).error());
            }
            auto vendor = compare(colVendor, keys.vendorKey, saved->vendorKey);
            if (!vendor) {
                return std::unexpected(std::move(vendor).error());
            }
            if (row.keyChangeNotFinished) {
                if (*secret == KeyAction::Add || *secret == KeyAction::Conflict ||
                    *vendor == KeyAction::Add || *vendor == KeyAction::Conflict) {
                    issues.push_back(ImportIssue{
                        .line = at.line,
                        .reason = QCoreApplication::translate(
                                      "hwio::stickerdb",
                                      "A key change of serial %1 is not finished; its saved keys "
                                      "are kept.")
                                      .arg(at.serial)
                                      .toStdString(),
                        .skipped = false});
                }
            } else {
                row.secretKeyConflict = *secret == KeyAction::Conflict;
                row.vendorKeyConflict = *vendor == KeyAction::Conflict;
                changes = changes || *secret == KeyAction::Add || *vendor == KeyAction::Add ||
                          row.secretKeyConflict || row.vendorKeyConflict;
                if (row.secretKeyConflict || row.vendorKeyConflict) {
                    ++counts.keyConflicts;
                }
            }
            row.kind = changes ? ImportRowKind::Updated : ImportRowKind::Unchanged;
            ++(changes ? counts.updated : counts.unchanged);
        }
        ImportAccess::rows(plan).push_back(std::move(row));
        ImportAccess::keys(plan).push_back(std::move(keys));
    }
    return std::make_shared<const ImportPlan>(std::move(plan));
}

Result<ImportResult> Worker::applyImport(const ImportPlan& plan, KeyConflictChoice choice) {
    const auto& rows = plan.rows();
    const auto& keys = ImportAccess::keys(plan);
    bool needKeys = false;
    for (const sticker::DeviceKeys& k : keys) {
        needKeys = needKeys || k.secretKey || k.vendorKey || k.previousSecretKey;
    }
    if (needKeys) {
        if (auto master = masterKey(); !master) {
            return std::unexpected(std::move(master).error());
        }
    }
    auto tx = sql::Transaction::begin(db());
    if (!tx) {
        return std::unexpected(std::move(tx).error());
    }
    auto count = stickerCount();
    if (!count) {
        return std::unexpected(std::move(count).error());
    }
    std::size_t newRows = 0;
    for (const ImportRow& row : rows) {
        auto present = exists(row.serial);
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
    ImportResult result;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const std::uint32_t serial = rows[i].serial;
        const sticker::DeviceKeys& file = keys[i];
        auto saved = util::readKeyRow(db(), serial);
        if (!saved) {
            return std::unexpected(std::move(saved).error());
        }
        bool changed = false;
        bool keysChanged = false;
        if (!saved->exists) {
            if (auto done = insertRow(serial, file.name); !done) {
                return std::unexpected(std::move(done).error());
            }
            if (auto done = replaceTags(serial, file.tags); !done) {
                return std::unexpected(std::move(done).error());
            }
            for (const auto& [column, key] :
                 {std::pair{colSecret, &file.secretKey}, std::pair{colVendor, &file.vendorKey},
                  std::pair{colPrevious, &file.previousSecretKey}}) {
                if (*key && (column != colPrevious || file.secretKey)) {
                    if (auto done = storeKey(serial, column, &**key); !done) {
                        return std::unexpected(std::move(done).error());
                    }
                    keysChanged = true;
                }
            }
            ++result.added;
        } else {
            if (!file.name.empty() && file.name != saved->name) {
                auto renamed =
                    sql::run(db(), QStringLiteral("UPDATE sticker SET name = ? WHERE serial = ?"),
                             {util::text(file.name), static_cast<qlonglong>(serial)});
                if (!renamed) {
                    return std::unexpected(std::move(renamed).error());
                }
                changed = true;
            }
            auto savedTags = tagsOf(serial);
            if (!savedTags) {
                return std::unexpected(std::move(savedTags).error());
            }
            const auto united = text::uniteTags(*savedTags, file.tags);
            if (united.size() <= maxTagsPerSticker && united != *savedTags) {
                if (auto done = replaceTags(serial, united); !done) {
                    return std::unexpected(std::move(done).error());
                }
                changed = true;
            }
            // A row with an unfinished key change keeps its keys (ADR-0344 ordering).
            if (!saved->previousSecretKey) {
                if (file.secretKey) {
                    auto current = loadKey(serial, colSecret, saved->secretKey);
                    if (!current) {
                        return std::unexpected(std::move(current).error());
                    }
                    if (!*current) {
                        if (auto done = storeKey(serial, colSecret, &*file.secretKey); !done) {
                            return std::unexpected(std::move(done).error());
                        }
                        keysChanged = true;
                    } else if (!(*current)->equals(*file.secretKey) &&
                               choice == KeyConflictChoice::UseFileKeys) {
                        // D13: the replaced key is kept as the previous key.
                        if (auto done = storeKey(serial, colPrevious, &**current); !done) {
                            return std::unexpected(std::move(done).error());
                        }
                        if (auto done = storeKey(serial, colSecret, &*file.secretKey); !done) {
                            return std::unexpected(std::move(done).error());
                        }
                        keysChanged = true;
                    }
                }
                if (file.vendorKey) {
                    auto current = loadKey(serial, colVendor, saved->vendorKey);
                    if (!current) {
                        return std::unexpected(std::move(current).error());
                    }
                    if (!*current || (!(*current)->equals(*file.vendorKey) &&
                                      choice == KeyConflictChoice::UseFileKeys)) {
                        if (auto done = storeKey(serial, colVendor, &*file.vendorKey); !done) {
                            return std::unexpected(std::move(done).error());
                        }
                        keysChanged = true;
                    }
                }
            }
            if (changed || keysChanged) {
                ++result.updated;
            }
        }
        if (keysChanged) {
            ++result.keysChanged;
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

Result<ExportResult> Worker::exportCsv(const std::filesystem::path& path,
                                       const ExportOptions& options) {
    const bool withVendor = options.withKeys && options.vendorKeys;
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
    struct Row {
        std::uint32_t serial = 0;
        std::string name;
        std::optional<std::vector<std::byte>> secret;
        std::optional<std::vector<std::byte>> previous;
        std::optional<std::vector<std::byte>> vendor;
    };
    std::vector<Row> rows;
    std::size_t savedSecrets = 0;
    std::size_t savedVendors = 0;
    while (query->next()) {
        Row row;
        row.serial = static_cast<std::uint32_t>(query->value(0).toLongLong());
        row.secret = util::fromBlob(query->value(2));
        row.vendor = util::fromBlob(query->value(4));
        savedSecrets += row.secret ? 1 : 0;
        savedVendors += row.vendor ? 1 : 0;
        if (selection && !selection->contains(row.serial)) {
            continue;
        }
        row.name = query->value(1).toString().toStdString();
        row.previous = util::fromBlob(query->value(3));
        rows.push_back(std::move(row));
    }
    bool anyPrevious = false;
    bool needKeys = false;
    for (const Row& row : rows) {
        anyPrevious = anyPrevious || (options.withKeys && row.previous.has_value());
        needKeys = needKeys || (options.withKeys && (row.secret || row.previous)) ||
                   (withVendor && row.vendor);
    }
    if (needKeys) {
        if (auto master = masterKey(); !master) {
            return std::unexpected(std::move(master).error());
        }
    }
    std::map<std::uint32_t, std::vector<std::string>> tags;
    if (options.tags) {
        auto tagRows = sql::run(db(), QStringLiteral("SELECT serial, tag FROM tag"));
        if (!tagRows) {
            return std::unexpected(std::move(tagRows).error());
        }
        while (tagRows->next()) {
            tags[static_cast<std::uint32_t>(tagRows->value(0).toLongLong())].push_back(
                tagRows->value(1).toString().toStdString());
        }
    }
    // The Manager's headers (buildSavedStickersCsv / ...WithVendorKey): serial,name,secret_key
    // [,vendor_key][,tags]; Monitor's previous_secret_key last, only with keys and only when an
    // exported row has an unfinished key change. Without keys the secret_key cells stay empty.
    std::vector<std::vector<std::string>> table;
    std::vector<std::string> header{"serial", "name", "secret_key"};
    if (withVendor) {
        header.emplace_back("vendor_key");
    }
    if (options.tags) {
        header.emplace_back("tags");
    }
    if (anyPrevious) {
        header.emplace_back("previous_secret_key");
    }
    table.push_back(std::move(header));
    ExportResult result;
    std::size_t exportedVendors = 0;
    const auto hexOf =
        [&](std::uint32_t serial, std::string_view column,
            const std::optional<std::vector<std::byte>>& stored) -> Result<std::string> {
        auto key = loadKey(serial, column, stored);
        if (!key) {
            return std::unexpected(std::move(key).error());
        }
        return *key ? (*key)->toHexForStorage() : std::string();
    };
    const auto wipeTable = [&table]() {
        for (auto& cells : table) {
            for (std::string& cell : cells) {
                util::wipe(cell);
            }
        }
    };
    for (const Row& row : rows) {
        std::vector<std::string> cells{std::to_string(row.serial), row.name, {}};
        if (options.withKeys) {
            auto secret = hexOf(row.serial, colSecret, row.secret);
            if (!secret) {
                wipeTable();
                return std::unexpected(std::move(secret).error());
            }
            cells[2] = std::move(*secret);
            result.withSecretKey += row.secret ? 1 : 0;
        }
        if (withVendor) {
            auto vendor = hexOf(row.serial, colVendor, row.vendor);
            if (!vendor) {
                wipeTable();
                return std::unexpected(std::move(vendor).error());
            }
            cells.push_back(std::move(*vendor));
            exportedVendors += row.vendor ? 1 : 0;
        }
        if (options.tags) {
            cells.push_back(text::joinTags(text::normalizeTags(tags[row.serial])));
        }
        if (anyPrevious) {
            auto previous = hexOf(row.serial, colPrevious, row.previous);
            if (!previous) {
                wipeTable();
                return std::unexpected(std::move(previous).error());
            }
            cells.push_back(std::move(*previous));
        }
        table.push_back(std::move(cells));
    }
    result.rows = rows.size();
    std::string text = sticker::formats::encodeCsv(table);
    wipeTable();

    QSaveFile file(QString::fromStdU16String(path.u16string()));
    file.setDirectWriteFallback(false);
    bool written = file.open(QIODevice::WriteOnly);
    if (written) {
        restrictToOwner(file); // with keys it holds them in plain text
        written = file.write(text.data(), static_cast<qint64>(text.size())) ==
                      static_cast<qint64>(text.size()) &&
                  file.commit();
    }
    util::wipe(text);
    if (!written) {
        return std::unexpected(
            makeError(ErrorCode::IoWriteFailed,
                      path.filename().string() + ": " + file.errorString().toStdString()));
    }
    // ADR-0467: the reminder counts from the last export that holds every saved key.
    result.completeKeyBackup = options.withKeys && result.withSecretKey == savedSecrets &&
                               (savedVendors == 0 || exportedVendors == savedVendors);
    if (result.completeKeyBackup) {
        auto tx = sql::Transaction::begin(db());
        if (!tx) {
            return std::unexpected(std::move(tx).error());
        }
        if (auto done = setMeta("last_export_with_keys", std::to_string(util::toMs(now())));
            !done) {
            return std::unexpected(std::move(done).error());
        }
        if (auto done = setMeta("keys_changed_since", "0"); !done) {
            return std::unexpected(std::move(done).error());
        }
        if (auto committed = tx->commit(); !committed) {
            return std::unexpected(std::move(committed).error());
        }
    }
    return result;
}

} // namespace hwio::stickerdb
