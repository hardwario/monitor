#include "text_rules.h"

#include "hwio/stickerdb/types.h"

#include <QChar>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <algorithm>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::stickerdb::text {

namespace {

QString cleanTag(const QString& raw) {
    QString tag;
    for (const QChar c : raw) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7F || c == QLatin1Char(';')) {
            continue;
        }
        tag += c;
    }
    tag = tag.trimmed();
    if (tag.size() > static_cast<qsizetype>(maxTagLength)) {
        tag = tag.left(static_cast<qsizetype>(maxTagLength)).trimmed();
    }
    return tag;
}

} // namespace

std::vector<std::string> normalizeTags(std::span<const std::string> tags) {
    std::vector<QString> out;
    std::set<QString> seen;
    for (const std::string& raw : tags) {
        // A tag given with ';' inside is several tags (as a CSV cell).
        const QString text = QString::fromUtf8(raw.data(), static_cast<qsizetype>(raw.size()));
        for (const QString& part : text.split(QLatin1Char(';'))) {
            const QString tag = cleanTag(part);
            if (tag.isEmpty() || !seen.insert(tag.toLower()).second) {
                continue;
            }
            out.push_back(tag);
        }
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

std::vector<std::string> uniteTags(std::span<const std::string> saved,
                                   std::span<const std::string> added) {
    std::vector<std::string> all(saved.begin(), saved.end());
    all.insert(all.end(), added.begin(), added.end());
    return normalizeTags(all);
}

std::string joinTags(std::span<const std::string> tags) {
    std::string out;
    for (const std::string& tag : tags) {
        if (!out.empty()) {
            out += ';';
        }
        out += tag;
    }
    return out;
}

std::optional<std::string> normalizeName(std::string_view name) {
    const auto first = name.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return std::string();
    }
    const auto last = name.find_last_not_of(" \t");
    std::string out(name.substr(first, last - first + 1));
    if (out.size() > maxNameLength) {
        return std::nullopt;
    }
    if (std::ranges::any_of(out, [](char c) {
            const auto u = static_cast<unsigned char>(c);
            return u < 0x20 || u == 0x7F;
        })) {
        return std::nullopt;
    }
    return out;
}

bool isValidResultId(std::string_view id) noexcept {
    if (id.empty() || id.size() > maxResultIdLength) {
        return false;
    }
    return std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    });
}

} // namespace hwio::stickerdb::text
