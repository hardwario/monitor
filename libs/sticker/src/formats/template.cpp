#include "hwio/sticker/formats/template.h"

#include "format_util.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/sticker/formats/config_json.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"

#include <QChar>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLatin1Char>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker::formats {

namespace {

constexpr std::array<std::uint32_t, 4> lorawanBasicFields{1, 2, 3, 5};
constexpr std::array<std::uint32_t, 2> intervalFields{2, 3};
constexpr std::array<std::uint32_t, 2> historyFields{4, 9};
constexpr std::array<std::uint32_t, 15> sensorFields{1,  2,  5,  6,  8,  9,  10, 15,
                                                     16, 17, 18, 22, 27, 28, 29};
constexpr std::array<std::uint32_t, 19> alarmFields{1,  3,  4,  5,  6,  7,  8,  9,  10, 11,
                                                    12, 13, 14, 15, 16, 17, 18, 20, 21};
constexpr std::array allSections{TemplateSection::LorawanBasics, TemplateSection::Interval,
                                 TemplateSection::Sensors, TemplateSection::History,
                                 TemplateSection::Alarms};

std::unexpected<Error> invalid(const QString& message) {
    return std::unexpected(detail::invalidArgument(message));
}

// Only the notes of a migration (not "unknown field ignored": curation drops those anyway).
void keepMigrationNotes(std::vector<ConfigNote>& target, const std::vector<ConfigNote>& source) {
    for (const ConfigNote& note : source) {
        if (note.kind != ConfigNoteKind::UnknownFieldIgnored) {
            addConfigNote(target, note);
        }
    }
}

// Migrated, decoded and curated template payload.
Result<proto::ConfigValues> decodePayload(std::span<const std::byte> payload,
                                          std::vector<ConfigNote>& notes) {
    std::vector<ConfigNote> found;
    const proto::Bytes migrated = migrateConfigPayload(payload, found);
    auto config = decodeAppConfig(migrated, found);
    if (!config) {
        return invalid(QCoreApplication::translate("hwio::sticker",
                                                   "This is not a valid configuration template."));
    }
    keepMigrationNotes(notes, found);
    return curateTemplate(*config, allTemplateSections());
}

QString lowerName(const std::string& name) { return QString::fromStdString(name).toLower(); }

std::string fileStem(std::string_view name) {
    QString stem;
    for (const QChar c : QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()))) {
        stem += (c.isLetterOrNumber() || c == QLatin1Char(' ') || c == QLatin1Char('-') ||
                 c == QLatin1Char('_') || c == QLatin1Char('.'))
                    ? c
                    : QLatin1Char('_');
    }
    stem = stem.trimmed();
    if (stem.isEmpty() || stem.startsWith(QLatin1Char('.'))) {
        stem.prepend(QStringLiteral("template"));
    }
    return stem.left(80).toStdString();
}

Status checkName(const std::string& name) {
    const QString trimmedName = QString::fromStdString(name).trimmed();
    if (trimmedName.isEmpty()) {
        return invalid(QCoreApplication::translate("hwio::sticker", "A template needs a name."));
    }
    if (std::cmp_greater(QString::fromStdString(name).size(), maxTemplateNameLength)) {
        return invalid(QCoreApplication::translate("hwio::sticker",
                                                   "A template name can have at most %1 "
                                                   "characters.")
                           .arg(maxTemplateNameLength));
    }
    return {};
}

} // namespace

std::set<TemplateSection> allTemplateSections() { return {allSections.begin(), allSections.end()}; }

proto::ConfigGroup templateSectionGroup(TemplateSection section) noexcept {
    switch (section) {
    case TemplateSection::LorawanBasics:
        return proto::ConfigGroup::Lorawan;
    case TemplateSection::Interval:
    case TemplateSection::History:
        return proto::ConfigGroup::Application;
    case TemplateSection::Sensors:
        return proto::ConfigGroup::Sensors;
    case TemplateSection::Alarms:
        return proto::ConfigGroup::Alarms;
    }
    return proto::ConfigGroup::Application;
}

std::span<const std::uint32_t> templateSectionFields(TemplateSection section) noexcept {
    switch (section) {
    case TemplateSection::LorawanBasics:
        return lorawanBasicFields;
    case TemplateSection::Interval:
        return intervalFields;
    case TemplateSection::History:
        return historyFields;
    case TemplateSection::Sensors:
        return sensorFields;
    case TemplateSection::Alarms:
        return alarmFields;
    }
    return {};
}

std::set<TemplateSection> templateSections(const proto::ConfigValues& config) {
    std::set<TemplateSection> out;
    for (const TemplateSection section : allSections) {
        const auto fields = templateSectionFields(section);
        if (std::ranges::any_of(fields, [&](std::uint32_t field) {
                return config.find(templateSectionGroup(section), field) != nullptr;
            })) {
            out.insert(section);
        }
    }
    return out;
}

proto::ConfigValues curateTemplate(const proto::ConfigValues& source,
                                   const std::set<TemplateSection>& sections) {
    proto::ConfigValues out;
    for (const TemplateSection section : sections) {
        const proto::ConfigGroup group = templateSectionGroup(section);
        for (const std::uint32_t field : templateSectionFields(section)) {
            if (const proto::FieldValue* value = source.find(group, field)) {
                out.set(group, field, *value);
            }
        }
    }
    return out;
}

std::string templateToJson(const ConfigTemplate& t) {
    QJsonObject object;
    object.insert(QStringLiteral("name"), QString::fromStdString(t.name));
    object.insert(QStringLiteral("payload_b64"),
                  QString::fromStdString(detail::toBase64(encodeAppConfig(t.config))));
    object.insert(QStringLiteral("created_at"), QString::fromStdString(t.createdAtIso));
    if (t.sourceSerial) {
        object.insert(QStringLiteral("source_serial"), static_cast<double>(*t.sourceSerial));
    }
    object.insert(QStringLiteral("schema"), configTemplateSchema);
    if (!t.migrationNotes.empty()) {
        QJsonArray notes;
        for (const ConfigNote& note : t.migrationNotes) {
            const std::string_view id = configNoteId(note.kind);
            notes.append(QString::fromLatin1(id.data(), static_cast<qsizetype>(id.size())));
        }
        object.insert(QStringLiteral("migration_notes"), notes);
    }
    return toPrettyJson(object);
}

Result<ConfigTemplate> templateFromJson(std::string_view text) {
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(text.data(), static_cast<qsizetype>(text.size())), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return invalid(QCoreApplication::translate("hwio::sticker",
                                                   "The file is not a configuration template."));
    }
    const QJsonObject json = document.object();
    if (!json.value(QStringLiteral("payload_b64")).isString()) {
        return invalid(QCoreApplication::translate("hwio::sticker",
                                                   "The file is not a configuration template."));
    }
    ConfigTemplate t;
    t.name = json.value(QStringLiteral("name")).toString().toStdString();
    if (auto ok = checkName(t.name); !ok) {
        return std::unexpected(std::move(ok.error()));
    }
    t.createdAtIso = json.value(QStringLiteral("created_at")).toString().toStdString();
    if (const QJsonValue serial = json.value(QStringLiteral("source_serial")); serial.isDouble()) {
        const double d = serial.toDouble();
        if (d >= 0 && d <= 4294967295.0 && std::floor(d) == d) {
            t.sourceSerial = static_cast<std::uint32_t>(d);
        }
    }
    for (const QJsonValue note : json.value(QStringLiteral("migration_notes")).toArray()) {
        if (const auto kind = configNoteFromId(note.toString().toStdString())) {
            addConfigNote(t.migrationNotes, ConfigNote{.kind = *kind, .field = {}});
        }
    }
    const auto payload =
        detail::fromBase64(json.value(QStringLiteral("payload_b64")).toString().toStdString());
    if (!payload) {
        return invalid(QCoreApplication::translate("hwio::sticker",
                                                   "This is not a valid configuration template."));
    }
    // Every payload is migrated (idempotent for schema 2) and re-curated.
    auto config = decodePayload(*payload, t.migrationNotes);
    if (!config) {
        return std::unexpected(std::move(config.error()));
    }
    t.config = std::move(*config);
    return t;
}

std::string templateToHex(const ConfigTemplate& t) {
    return detail::toHexUpper(encodeAppConfig(t.config));
}

Result<ConfigTemplate> templateFromHex(std::string_view hex, std::string name,
                                       std::string createdAtIso) {
    if (hex.size() > maxTemplateHexLength) {
        return invalid(QCoreApplication::translate(
            "hwio::sticker", "This code is too long to be a configuration template."));
    }
    const auto trimmedStart = hex.find_first_not_of(" \t\r\n");
    const auto trimmedEnd = hex.find_last_not_of(" \t\r\n");
    const std::string_view body = trimmedStart == std::string_view::npos
                                      ? std::string_view()
                                      : hex.substr(trimmedStart, trimmedEnd - trimmedStart + 1);
    const auto bytes = detail::fromHex(body);
    if (!bytes || bytes->empty()) {
        return invalid(QCoreApplication::translate(
            "hwio::sticker", "This code is not a valid configuration template."));
    }
    if (auto ok = checkName(name); !ok) {
        return std::unexpected(std::move(ok.error()));
    }
    ConfigTemplate t;
    auto config = decodePayload(*bytes, t.migrationNotes);
    if (!config) {
        return std::unexpected(std::move(config.error()));
    }
    if (config->empty()) {
        return invalid(QCoreApplication::translate(
            "hwio::sticker", "This code does not contain any configuration template fields."));
    }
    t.name = std::move(name);
    t.createdAtIso = std::move(createdAtIso);
    t.config = std::move(*config);
    return t;
}

Result<ConfigTemplate> readTemplateFile(const std::filesystem::path& file) {
    auto text = detail::readBoundedFile(file, TemplateStore::maxTemplateFileSize);
    if (!text) {
        return std::unexpected(std::move(text.error()));
    }
    auto t = templateFromJson(*text);
    if (!t) {
        t.error().detail = detail::toQString(file).toStdString();
    }
    return t;
}

TemplateStore::TemplateStore(std::filesystem::path directory) : m_directory(std::move(directory)) {}

Result<std::vector<TemplateStore::Entry>>
TemplateStore::entries(std::vector<std::filesystem::path>* skipped) const {
    std::vector<Entry> out;
    const QDir dir(detail::toQString(m_directory));
    if (!dir.exists()) {
        return out;
    }
    if (!dir.isReadable()) {
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed, detail::toQString(m_directory).toStdString()));
    }
    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QFileInfo& info : files) {
        if (out.size() >= maxTemplates) {
            break;
        }
        const std::filesystem::path path = detail::fromQString(info.absoluteFilePath());
        auto t = readTemplateFile(path);
        if (!t) {
            if (skipped != nullptr) {
                skipped->push_back(path);
            }
            continue;
        }
        out.push_back(Entry{.file = path, .t = std::move(*t)});
    }
    return out;
}

Result<TemplateStore::Listing> TemplateStore::list() const {
    Listing listing;
    auto all = entries(&listing.skipped);
    if (!all) {
        return std::unexpected(std::move(all.error()));
    }
    for (Entry& e : *all) {
        listing.templates.push_back(std::move(e.t));
    }
    std::ranges::stable_sort(listing.templates,
                             [](const ConfigTemplate& a, const ConfigTemplate& b) {
                                 return lowerName(a.name) < lowerName(b.name);
                             });
    return listing;
}

Result<std::optional<ConfigTemplate>> TemplateStore::load(std::string_view name) const {
    auto all = entries(nullptr);
    if (!all) {
        return std::unexpected(std::move(all.error()));
    }
    for (Entry& e : *all) {
        if (e.t.name == name) {
            return std::optional<ConfigTemplate>(std::move(e.t));
        }
    }
    return std::optional<ConfigTemplate>{};
}

Status TemplateStore::save(const ConfigTemplate& t) {
    if (auto ok = checkName(t.name); !ok) {
        return ok;
    }
    ConfigTemplate curated = t;
    curated.config = curateTemplate(t.config, allTemplateSections());
    const std::string text = templateToJson(curated);
    if (text.size() > maxTemplateFileSize) {
        return invalid(
            QCoreApplication::translate("hwio::sticker", "The template is larger than %1 KiB.")
                .arg(maxTemplateFileSize / 1024));
    }
    std::vector<std::filesystem::path> skipped;
    auto all = entries(&skipped);
    if (!all) {
        return std::unexpected(std::move(all.error()));
    }
    std::optional<std::filesystem::path> target;
    std::set<QString> used;
    for (const Entry& e : *all) {
        if (e.t.name == t.name) {
            target = e.file;
        }
        used.insert(detail::toQString(e.file.filename()).toLower());
    }
    for (const auto& path : skipped) {
        used.insert(detail::toQString(path.filename()).toLower());
    }
    if (!target) {
        if (all->size() + skipped.size() >= maxTemplates) {
            return invalid(QCoreApplication::translate("hwio::sticker",
                                                       "The template folder already holds %1 "
                                                       "templates.")
                               .arg(maxTemplates));
        }
        const std::string stem = fileStem(t.name);
        std::string fileName = stem + ".json";
        for (int n = 2; used.contains(QString::fromStdString(fileName).toLower()); ++n) {
            fileName = stem + "-" + std::to_string(n) + ".json";
        }
        if (!QDir().mkpath(detail::toQString(m_directory))) {
            return std::unexpected(
                makeError(ErrorCode::IoWriteFailed, detail::toQString(m_directory).toStdString()));
        }
        target = m_directory / detail::fromQString(QString::fromStdString(fileName));
    }
    return detail::writeFileAtomically(*target, text);
}

Status TemplateStore::remove(std::string_view name) {
    auto all = entries(nullptr);
    if (!all) {
        return std::unexpected(std::move(all.error()));
    }
    for (const Entry& e : *all) {
        if (e.t.name == name) {
            QFile file(detail::toQString(e.file));
            if (!file.remove()) {
                return std::unexpected(makeError(
                    ErrorCode::IoWriteFailed,
                    (detail::toQString(e.file) + QStringLiteral(": ") + file.errorString())
                        .toStdString()));
            }
        }
    }
    return {};
}

Result<ConfigTemplate> TemplateStore::importFile(const std::filesystem::path& file) {
    auto t = readTemplateFile(file);
    if (!t) {
        return t;
    }
    if (auto ok = save(*t); !ok) {
        return std::unexpected(std::move(ok.error()));
    }
    return t;
}

Status TemplateStore::exportFile(std::string_view name, const std::filesystem::path& file) const {
    auto t = load(name);
    if (!t) {
        return std::unexpected(std::move(t.error()));
    }
    if (!*t) {
        return std::unexpected(makeError(ErrorCode::IoFileNotFound, std::string(name)));
    }
    return detail::writeFileAtomically(file, templateToJson(**t));
}

} // namespace hwio::sticker::formats
