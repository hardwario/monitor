#pragma once

// RFC 4180 CSV as the HARDWARIO Manager app writes and reads it (csv_codec.dart; ADR-0344,
// ADR-0350): comma separated, a field is quoted only when it contains ',', '"', CR or LF, an
// embedded '"' is doubled. Reading accepts LF and CRLF (and a lone CR), a trailing line break does
// not add an empty record, and a blank line is one record with a single empty field.

#include "hwio/core/result.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::sticker::formats {

struct CsvRecord {
    std::vector<std::string> fields;
    std::size_t line = 0; // 1-based physical line the record starts on
};

// Bound of the fields of one record (a CSV with more columns is not one of ours).
inline constexpr std::size_t maxCsvFields = 1024;

// Decodes `text` into at most `maxRecords` records (blank lines count). Errors:
// usage.invalid_argument when the text ends inside a quoted field, a record has more than
// maxCsvFields fields or there are more than `maxRecords` records (the line in the message).
[[nodiscard]] Result<std::vector<CsvRecord>> decodeCsv(std::string_view text,
                                                       std::size_t maxRecords);

// Whether a record is blank (every field empty or whitespace only).
[[nodiscard]] bool isBlankRecord(const std::vector<std::string>& fields) noexcept;

// One field, quoted when it has to be.
[[nodiscard]] std::string encodeCsvField(std::string_view value);
// The rows, each followed by `lineEnding` (the Manager writes CRLF).
[[nodiscard]] std::string encodeCsv(const std::vector<std::vector<std::string>>& rows,
                                    std::string_view lineEnding = "\r\n");

} // namespace hwio::sticker::formats
