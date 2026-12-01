#include "hwio/sticker/formats/csv.h"

#include "format_util.h"
#include "hwio/core/result.h"

#include <QCoreApplication>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker::formats {

namespace {

// RFC 4180 reader state (csv_codec.dart decodeCsv).
class CsvReader {
public:
    CsvReader(std::string_view text, std::size_t maxRecords)
        : m_text(text), m_maxRecords(maxRecords) {}

    Result<std::vector<CsvRecord>> run() {
        while (m_pos < m_text.size()) {
            const Status step = m_inQuotes ? quoted() : plain();
            if (!step) {
                return std::unexpected(step.error());
            }
        }
        if (m_inQuotes) {
            return std::unexpected(detail::invalidArgument(
                QCoreApplication::translate("hwio::sticker",
                                            "Line %1: a quoted field is not closed.")
                    .arg(m_recordLine)));
        }
        if (m_pending) {
            if (auto ok = endRecord(); !ok) {
                return std::unexpected(ok.error());
            }
        }
        return std::move(m_records);
    }

private:
    Status quoted() {
        const char c = m_text[m_pos];
        if (c != '"') {
            m_line += c == '\n' ? 1 : 0;
            m_field += c;
            ++m_pos;
        } else if (m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '"') {
            m_field += '"';
            m_pos += 2;
        } else {
            m_inQuotes = false;
            ++m_pos;
        }
        return {};
    }

    Status plain() {
        const char c = m_text[m_pos];
        if (c == '"') {
            m_inQuotes = true;
            m_pending = true;
            ++m_pos;
            return {};
        }
        if (c == ',') {
            m_pending = true;
            ++m_pos;
            return endField();
        }
        if (c == '\r' || c == '\n') {
            const bool crlf = c == '\r' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '\n';
            m_pos += crlf ? 2 : 1;
            auto ok = endRecord();
            ++m_line;
            m_recordLine = m_line;
            return ok;
        }
        m_field += c;
        m_pending = true;
        ++m_pos;
        return {};
    }

    Status endField() {
        if (m_record.fields.size() >= maxCsvFields) {
            return std::unexpected(detail::invalidArgument(
                QCoreApplication::translate("hwio::sticker", "Line %1: more than %2 columns.")
                    .arg(m_recordLine)
                    .arg(maxCsvFields)));
        }
        m_record.fields.push_back(std::move(m_field));
        m_field.clear();
        return {};
    }

    Status endRecord() {
        if (auto ok = endField(); !ok) {
            return ok;
        }
        if (m_records.size() >= m_maxRecords) {
            return std::unexpected(detail::invalidArgument(
                QCoreApplication::translate("hwio::sticker", "Line %1: more than %2 rows.")
                    .arg(m_recordLine)
                    .arg(m_maxRecords)));
        }
        m_record.line = m_recordLine;
        m_records.push_back(std::move(m_record));
        m_record = {};
        m_pending = false;
        return {};
    }

    std::string_view m_text;
    std::size_t m_maxRecords;
    std::vector<CsvRecord> m_records;
    CsvRecord m_record;
    std::string m_field;
    std::size_t m_pos = 0;
    std::size_t m_line = 1;
    std::size_t m_recordLine = 1;
    bool m_inQuotes = false;
    bool m_pending = false; // a field or record is in progress
};

} // namespace

Result<std::vector<CsvRecord>> decodeCsv(std::string_view text, std::size_t maxRecords) {
    return CsvReader(text, maxRecords).run();
}

bool isBlankRecord(const std::vector<std::string>& fields) noexcept {
    return std::ranges::all_of(fields, [](const std::string& f) {
        return std::ranges::all_of(
            f, [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; });
    });
}

std::string encodeCsvField(std::string_view value) {
    if (value.find_first_of(",\"\r\n") == std::string_view::npos) {
        return std::string(value);
    }
    std::string out = "\"";
    for (const char c : value) {
        if (c == '"') {
            out += '"';
        }
        out += c;
    }
    out += '"';
    return out;
}

std::string encodeCsv(const std::vector<std::vector<std::string>>& rows,
                      std::string_view lineEnding) {
    std::string out;
    for (const auto& row : rows) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (i > 0) {
                out += ',';
            }
            out += encodeCsvField(row[i]);
        }
        out += lineEnding;
    }
    return out;
}

} // namespace hwio::sticker::formats
