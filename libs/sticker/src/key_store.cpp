#include "hwio/sticker/key_store.h"

#include "formats/format_util.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/key_provider.h"

#include <QChar>
#include <QCoreApplication>
#include <QString>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <chrono>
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
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace hwio::sticker {

namespace {

// ADR-0505: retries of the key file write (at most writeRetries x writeRetryGap = 1 s more).
constexpr int writeRetries = 4;
constexpr std::chrono::milliseconds writeRetryGap{250};

constexpr std::string_view bom = "\xEF\xBB\xBF";
constexpr qsizetype maxTagLength = 32;
constexpr std::size_t noColumn = static_cast<std::size_t>(-1);

// A key cell: the parsed key, or the text of a cell that is not a valid key (kept so that
// rewriting the file does not destroy it).
struct KeyCell {
    std::optional<crypto::SecretKey> key;
    std::string invalidText;

    [[nodiscard]] bool empty() const noexcept { return !key && invalidText.empty(); }
    [[nodiscard]] KeyCell clone() const {
        KeyCell out;
        if (key) {
            out.key = key->clone();
        }
        out.invalidText = invalidText;
        return out;
    }
};

// Move-only (KeyCell holds a SecretKey). Said explicitly: the MSVC STL's std::map move is not
// noexcept, so std::vector<Row> would otherwise pick the (ill-formed) copy when it grows.
struct Row {
    Row() = default;
    Row(const Row&) = delete;
    Row& operator=(const Row&) = delete;
    Row(Row&&) = default;
    Row& operator=(Row&&) = default;
    ~Row() = default;

    std::size_t line = 0;
    bool blank = false;
    std::vector<std::string> cells; // key columns are empty here: see keys
    std::map<std::size_t, KeyCell> keys;
};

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
    std::ranges::transform(out, out.begin(), [](char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return out;
}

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

std::vector<std::string> normalizeTags(std::string_view cell) {
    std::vector<QString> out;
    std::set<QString> seen;
    const QString text = QString::fromUtf8(cell.data(), static_cast<qsizetype>(cell.size()));
    for (const QString& raw : text.split(QLatin1Char(';'))) {
        QString tag;
        for (const QChar c : raw) {
            if (c.unicode() < 0x20 || c.unicode() == 0x7F || c == QLatin1Char(';')) {
                continue;
            }
            tag += c;
        }
        tag = tag.trimmed();
        if (tag.size() > maxTagLength) {
            tag = tag.left(maxTagLength).trimmed();
        }
        if (tag.isEmpty() || !seen.insert(tag.toLower()).second) {
            continue;
        }
        out.push_back(tag);
    }
    std::ranges::stable_sort(
        out, [](const QString& a, const QString& b) { return a.toLower() < b.toLower(); });
    std::vector<std::string> result;
    result.reserve(out.size());
    for (const QString& tag : out) {
        result.push_back(tag.toStdString());
    }
    return result;
}

Error fileInvalid(const QString& cause, std::string detail) {
    Error error = makeError(ErrorCode::StickerKeysFileInvalid, std::move(detail));
    error.cause = cause.toStdString();
    return error;
}

} // namespace

struct KeyStore::Data {
    std::filesystem::path path;
    bool hasBom = false;
    std::string lineEnding = "\n";
    std::size_t headerIndex = 0; // index of the header in rows
    std::vector<std::string> header;
    std::optional<std::size_t> colSerial;
    std::optional<std::size_t> colName;
    std::optional<std::size_t> colSecret;
    std::optional<std::size_t> colVendor;
    std::optional<std::size_t> colTags;
    std::optional<std::size_t> colPrevious;
    std::vector<Row> rows;                      // every record of the file, the header included
    std::map<std::uint32_t, std::size_t> index; // serial -> row
    std::vector<KeyStoreWarning> warnings;

    [[nodiscard]] bool isKeyColumn(std::size_t col) const {
        return col == colSecret || col == colVendor || col == colPrevious;
    }

    [[nodiscard]] static std::string cell(const Row& row, std::optional<std::size_t> col) {
        if (!col || *col >= row.cells.size()) {
            return {};
        }
        return trimmed(row.cells[*col]);
    }

    [[nodiscard]] static const KeyCell* keyCell(const Row& row, std::optional<std::size_t> col) {
        if (!col) {
            return nullptr;
        }
        const auto it = row.keys.find(*col);
        return it == row.keys.end() ? nullptr : &it->second;
    }

    void warn(std::size_t line, KeyStoreWarningKind kind, const QString& reason) {
        warnings.push_back(
            KeyStoreWarning{.line = line, .reason = reason.toStdString(), .kind = kind});
    }

    // The column of `col`, appended to the header as `name` when the file has none.
    std::size_t ensureColumn(std::optional<std::size_t>& col, std::string_view name) {
        if (!col) {
            col = addColumn(name);
        }
        return col.value_or(noColumn);
    }

    std::size_t addColumn(std::string_view name) {
        const std::size_t oldWidth = header.size();
        header.emplace_back(name);
        rows[headerIndex].cells.emplace_back(name);
        for (std::size_t i = headerIndex + 1; i < rows.size(); ++i) {
            Row& row = rows[i];
            if (!row.blank && row.cells.size() == oldWidth) {
                row.cells.emplace_back();
            }
        }
        return oldWidth;
    }

    // Moves the records into rows and finds the header (the first non-blank record).
    [[nodiscard]] Status takeRecords(std::vector<formats::CsvRecord>& records) {
        bool headerSeen = false;
        std::size_t dataRows = 0;
        for (formats::CsvRecord& record : records) {
            Row row;
            row.line = record.line;
            row.blank = formats::isBlankRecord(record.fields);
            row.cells = std::move(record.fields);
            if (!row.blank && !headerSeen) {
                headerSeen = true;
                headerIndex = rows.size();
            } else if (!row.blank && ++dataRows > KeyStore::maxRows) {
                wipeCells();
                return std::unexpected(
                    fileInvalid(QCoreApplication::translate(
                                    "hwio::sticker", "Line %1: the file has more than %2 rows.")
                                    .arg(row.line)
                                    .arg(KeyStore::maxRows),
                                {}));
            }
            rows.push_back(std::move(row));
        }
        if (!headerSeen) {
            return std::unexpected(fileInvalid(
                QCoreApplication::translate("hwio::sticker", "The file is empty."), {}));
        }
        return {};
    }

    void wipeCells() {
        for (Row& r : rows) {
            for (std::string& c : r.cells) {
                formats::detail::wipe(c);
            }
        }
    }

    void assignColumns() {
        const Row& headerRow = rows[headerIndex];
        const std::array<std::pair<std::string_view, std::optional<std::size_t>*>, 6> names{{
            {"serial", &colSerial},
            {"name", &colName},
            {"secret_key", &colSecret},
            {"vendor_key", &colVendor},
            {"tags", &colTags},
            {"previous_secret_key", &colPrevious},
        }};
        for (std::size_t col = 0; col < headerRow.cells.size(); ++col) {
            header.push_back(headerRow.cells[col]);
            const std::string name = lower(trimmed(headerRow.cells[col]));
            for (const auto& [columnName, target] : names) {
                // The first column of a name wins (Manager indexOf).
                if (name == columnName && !target->has_value()) {
                    *target = col;
                }
            }
        }
    }

    // Key cells leave the text table here and live as SecretKey only.
    void extractKeys(Row& row) const {
        for (std::size_t col = 0; col < row.cells.size(); ++col) {
            if (!isKeyColumn(col)) {
                continue;
            }
            std::string cellText = trimmed(row.cells[col]);
            if (!cellText.empty()) {
                KeyCell keyCell;
                if (auto key = crypto::SecretKey::fromHex(cellText)) {
                    keyCell.key = std::move(*key);
                } else {
                    keyCell.invalidText = row.cells[col];
                }
                row.keys.emplace(col, std::move(keyCell));
            }
            formats::detail::wipe(cellText);
            formats::detail::wipe(row.cells[col]);
        }
    }

    // Indexes a data row by serial and warns about what is wrong with it.
    void indexRow(std::size_t i) {
        const Row& row = rows[i];
        const auto serial = parseSerial(cell(row, colSerial));
        if (!serial) {
            warn(row.line, KeyStoreWarningKind::InvalidSerial,
                 QCoreApplication::translate(
                     "hwio::sticker",
                     "The serial is not a number from 1 to 4294967295; the row is skipped."));
            return;
        }
        if (index.contains(*serial)) {
            warn(row.line, KeyStoreWarningKind::DuplicateSerial,
                 QCoreApplication::translate("hwio::sticker",
                                             "Serial %1 is listed again; the row is skipped.")
                     .arg(*serial));
            return;
        }
        index.emplace(*serial, i);
        warnKeys(row, *serial);
    }

    void warnKeys(const Row& row, std::uint32_t serial) {
        if (const KeyCell* secret = keyCell(row, colSecret); secret != nullptr) {
            if (!secret->key) {
                warn(row.line, KeyStoreWarningKind::SecretKeyMalformed,
                     QCoreApplication::translate(
                         "hwio::sticker",
                         "The secret key of serial %1 is not 32 hexadecimal digits; it is "
                         "ignored.")
                         .arg(serial));
            } else if (secret->key->isZero()) {
                warn(row.line, KeyStoreWarningKind::SecretKeyAllZero,
                     QCoreApplication::translate(
                         "hwio::sticker",
                         "The secret key of serial %1 is all zeros (not set); it is ignored.")
                         .arg(serial));
            }
        }
        if (const KeyCell* vendor = keyCell(row, colVendor); vendor != nullptr && !vendor->key) {
            warn(row.line, KeyStoreWarningKind::VendorKeyMalformed,
                 QCoreApplication::translate(
                     "hwio::sticker",
                     "The vendor key of serial %1 is not 32 hexadecimal digits; it is ignored.")
                     .arg(serial));
        }
        if (const KeyCell* previous = keyCell(row, colPrevious);
            previous != nullptr && !previous->key) {
            warn(row.line, KeyStoreWarningKind::PreviousSecretKeyMalformed,
                 QCoreApplication::translate("hwio::sticker",
                                             "The previous secret key of serial %1 is not 32 "
                                             "hexadecimal digits; it is ignored.")
                     .arg(serial));
        }
    }

    [[nodiscard]] std::string serialize() const {
        std::vector<std::vector<std::string>> table;
        table.reserve(rows.size());
        for (const Row& row : rows) {
            std::vector<std::string> cells = row.cells;
            for (const auto& [col, key] : row.keys) {
                if (col >= cells.size()) {
                    cells.resize(col + 1);
                }
                cells[col] = key.key ? key.key->toHexForStorage() : key.invalidText;
            }
            table.push_back(std::move(cells));
        }
        std::string text = hasBom ? std::string(bom) : std::string();
        text += formats::encodeCsv(table, lineEnding);
        for (auto& cells : table) {
            for (auto& c : cells) {
                formats::detail::wipe(c);
            }
        }
        return text;
    }
};

KeyStore::KeyStore(std::unique_ptr<Data> data) : m_data(std::move(data)) {}
KeyStore::KeyStore(KeyStore&&) noexcept = default;
KeyStore& KeyStore::operator=(KeyStore&&) noexcept = default;
KeyStore::~KeyStore() = default;

Result<KeyStore> KeyStore::load(const std::filesystem::path& path) {
    auto text = formats::detail::readBoundedFile(path, maxFileSize);
    if (!text) {
        if (text.error().code == ErrorCode::UsageInvalidArgument) {
            return std::unexpected(fileInvalid(
                QCoreApplication::translate("hwio::sticker", "The file is larger than 16 MiB."),
                formats::detail::toQString(path).toStdString()));
        }
        return std::unexpected(std::move(text.error()));
    }
    auto store = parse(*text);
    formats::detail::wipe(*text);
    if (!store) {
        store.error().detail = formats::detail::toQString(path).toStdString();
        return store;
    }
    store->m_data->path = path;
    return store;
}

Result<KeyStore> KeyStore::parse(std::string_view text) {
    auto data = std::make_unique<Data>();
    if (text.starts_with(bom)) {
        data->hasBom = true;
        text.remove_prefix(bom.size());
    }
    if (text.size() > maxFileSize) {
        return std::unexpected(fileInvalid(
            QCoreApplication::translate("hwio::sticker", "The file is larger than 16 MiB."), {}));
    }
    if (const auto lf = text.find('\n'); lf != std::string_view::npos) {
        data->lineEnding = (lf > 0 && text[lf - 1] == '\r') ? "\r\n" : "\n";
    }

    // Header + rows + blank lines; maxRows data rows are checked below.
    auto records = formats::decodeCsv(text, maxRows + 1 + (maxRows / 2));
    if (!records) {
        return std::unexpected(fileInvalid(QString::fromStdString(records.error().message), {}));
    }

    if (auto taken = data->takeRecords(*records); !taken) {
        return std::unexpected(std::move(taken.error()));
    }
    data->assignColumns();
    if (!data->colSerial) {
        return std::unexpected(
            fileInvalid(QCoreApplication::translate("hwio::sticker",
                                                    "Line %1: the header has no \"serial\" column.")
                            .arg(data->rows[data->headerIndex].line),
                        {}));
    }
    for (std::size_t i = data->headerIndex + 1; i < data->rows.size(); ++i) {
        if (!data->rows[i].blank) {
            data->extractKeys(data->rows[i]);
            data->indexRow(i);
        }
    }
    return KeyStore(std::move(data));
}

std::optional<DeviceKeys> KeyStore::find(std::uint32_t serial) {
    return std::as_const(*this).find(serial);
}

std::optional<DeviceKeys> KeyStore::find(std::uint32_t serial) const {
    const auto it = m_data->index.find(serial);
    if (it == m_data->index.end()) {
        return std::nullopt;
    }
    const Row& row = m_data->rows[it->second];
    DeviceKeys keys;
    keys.serial = serial;
    keys.name = Data::cell(row, m_data->colName);
    if (const KeyCell* c = Data::keyCell(row, m_data->colSecret);
        c != nullptr && c->key && !c->key->isZero()) {
        keys.secretKey = c->key->clone();
    }
    if (const KeyCell* c = Data::keyCell(row, m_data->colVendor); c != nullptr && c->key) {
        keys.vendorKey = c->key->clone();
    }
    if (const KeyCell* c = Data::keyCell(row, m_data->colPrevious);
        c != nullptr && c->key && !c->key->isZero()) {
        keys.previousSecretKey = c->key->clone();
    }
    keys.tags = normalizeTags(Data::cell(row, m_data->colTags));
    return keys;
}

std::span<const KeyStoreWarning> KeyStore::warnings() const { return m_data->warnings; }

std::size_t KeyStore::size() const { return m_data->index.size(); }

const std::filesystem::path& KeyStore::path() const { return m_data->path; }

Status KeyStore::stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next) {
    return rewrite(serial, Change::Stage, &next);
}

Status KeyStore::commitNewSecret(std::uint32_t serial) {
    return rewrite(serial, Change::Commit, nullptr);
}

Status KeyStore::rollbackNewSecret(std::uint32_t serial) {
    return rewrite(serial, Change::Rollback, nullptr);
}

Status KeyStore::rewrite(std::uint32_t serial, Change change, const crypto::SecretKey* next) {
    if (m_data->path.empty()) {
        return std::unexpected(
            makeError(ErrorCode::StickerKeysWriteFailed, "the key store has no file"));
    }
    // Read the file again: edits made since load() are kept, and the change applies to the file
    // as it is now.
    auto fresh = load(m_data->path);
    if (!fresh) {
        return std::unexpected(std::move(fresh.error()));
    }
    Data& data = *fresh->m_data;
    const auto it = data.index.find(serial);
    if (it == data.index.end()) {
        Error error = makeError(ErrorCode::StickerUnknownDevice, std::to_string(serial));
        error.message =
            QCoreApplication::translate("hwio::sticker", "No key for STICKER %1 in the key file.")
                .arg(serial)
                .toStdString();
        return std::unexpected(std::move(error));
    }
    const std::size_t rowIndex = it->second;

    const auto previousEmpty = [&]() {
        const KeyCell* previous = Data::keyCell(data.rows[rowIndex], data.colPrevious);
        return previous == nullptr || previous->empty();
    };

    switch (change) {
    case Change::Stage: {
        if (!previousEmpty()) {
            return std::unexpected(formats::detail::invalidArgument(
                QCoreApplication::translate(
                    "hwio::sticker",
                    "A key change of STICKER %1 is not finished: the key file still has its "
                    "previous secret key. Read the device first.")
                    .arg(serial),
                std::to_string(serial)));
        }
        const std::size_t secretCol = data.ensureColumn(data.colSecret, "secret_key");
        const std::size_t previousCol = data.ensureColumn(data.colPrevious, "previous_secret_key");
        Row& row = data.rows[rowIndex];
        if (const auto current = row.keys.find(secretCol); current != row.keys.end()) {
            row.keys.insert_or_assign(previousCol, current->second.clone());
        }
        KeyCell cell;
        cell.key = next->clone();
        row.keys.insert_or_assign(secretCol, std::move(cell));
        break;
    }
    case Change::Commit:
        if (previousEmpty()) {
            m_data = std::move(fresh->m_data);
            return {};
        }
        data.rows[rowIndex].keys.erase(data.colPrevious.value_or(noColumn));
        break;
    case Change::Rollback: {
        if (previousEmpty()) {
            m_data = std::move(fresh->m_data);
            return {};
        }
        const std::size_t secretCol = data.ensureColumn(data.colSecret, "secret_key");
        const std::size_t previousCol = data.colPrevious.value_or(noColumn);
        Row& row = data.rows[rowIndex];
        KeyCell previous = row.keys.at(previousCol).clone();
        row.keys.erase(previousCol);
        row.keys.insert_or_assign(secretCol, std::move(previous));
        break;
    }
    }

    std::string text = data.serialize();
    const auto writeFailed = [&](std::string detail) {
        formats::detail::wipe(text);
        return std::unexpected(makeError(ErrorCode::StickerKeysWriteFailed, std::move(detail)));
    };

    // FILE.bak: the file as it is before this change.
    std::filesystem::path backup = data.path;
    backup += ".bak";
    std::error_code ec;
    std::filesystem::copy_file(data.path, backup, std::filesystem::copy_options::overwrite_existing,
                               ec);
    if (ec) {
        return writeFailed(formats::detail::toQString(backup).toStdString() + ": " + ec.message());
    }
    // ADR-0505: Windows refuses to replace a file another program holds open (antivirus, a
    // backup tool, an editor or a spreadsheet reading it); that is usually over in moments. A
    // few bounded retries before reporting the failure; nothing has been sent to the STICKER.
    auto written = formats::detail::writeFileAtomically(data.path, text);
    for (int retry = 0; !written && retry < writeRetries; ++retry) {
        std::this_thread::sleep_for(writeRetryGap);
        written = formats::detail::writeFileAtomically(data.path, text);
    }
    if (!written) {
        return writeFailed(std::move(written.error().detail));
    }
    formats::detail::wipe(text);
    // The in-memory state follows the file (warnings as of the reload).
    auto reloaded = load(data.path);
    m_data = reloaded ? std::move(reloaded->m_data) : std::move(fresh->m_data);
    return {};
}

} // namespace hwio::sticker
