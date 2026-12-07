#include "sticker_db_commands.h"

#include "cli_app.h"
#include "confirm.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"
#include "sticker_store.h"

#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QtTypes>

#include <CLI/CLI.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hwio::cli {

namespace {

// Serials of differing keys listed in the human review (all of them in --json).
constexpr std::size_t maxListedConflicts = 20;

struct ImportOptions {
    std::string file;
    std::string keys; // "file", "keep" or "" (not given)
    bool yes = false;
};

Error usage(std::string message, std::string detail = {}) {
    Error error = makeError(ErrorCode::UsageInvalidArgument, std::move(detail));
    setUntranslatedText(error, ErrorText::Message, std::move(message));
    return error;
}

Result<std::string> readFile(const std::string& path) {
    QFile in(QString::fromStdString(path));
    if (!in.open(QIODevice::ReadOnly)) {
        return std::unexpected(makeError(
            ErrorCode::IoReadFailed, std::format("{}: {}", path, in.errorString().toStdString())));
    }
    if (in.size() > static_cast<qint64>(stickerdb::maxImportFileSize)) {
        return std::unexpected(
            makeError(ErrorCode::StickerDbImportInvalid,
                      std::format("{}: larger than {} bytes", path, stickerdb::maxImportFileSize)));
    }
    return in.read(static_cast<qint64>(stickerdb::maxImportFileSize) + 1).toStdString();
}

std::vector<std::uint32_t> conflictSerials(const stickerdb::ImportPlan& plan) {
    std::vector<std::uint32_t> serials;
    for (const stickerdb::ImportRow& row : plan.rows()) {
        if (row.secretKeyConflict || row.vendorKeyConflict) {
            serials.push_back(row.serial);
        }
    }
    return serials;
}

// The review as text and as the "review" object of --json. Never a key.
std::string reviewText(const std::string& file, const stickerdb::ImportPlan& plan,
                       const std::vector<std::uint32_t>& conflicts) {
    const stickerdb::ImportCounts& c = plan.counts();
    std::string text = std::format("{}: new {}, updated {}, unchanged {}, skipped {}.\n", file,
                                   c.newRows, c.updated, c.unchanged, c.skipped);
    for (const stickerdb::ImportIssue& issue : plan.issues()) {
        text += std::format("  Line {}: {}{}\n", issue.line, issue.reason,
                            issue.skipped ? " (skipped)" : "");
    }
    if (!conflicts.empty()) {
        std::string list;
        for (std::size_t i = 0; i < conflicts.size() && i < maxListedConflicts; ++i) {
            list += (i == 0 ? "" : ", ") + std::to_string(conflicts.at(i));
        }
        if (conflicts.size() > maxListedConflicts) {
            list += ", …";
        }
        text += std::format("Saved STICKERs whose key in the file is different: {} ({}).\n",
                            conflicts.size(), list);
    }
    return text;
}

QJsonObject reviewJson(const stickerdb::ImportPlan& plan,
                       const std::vector<std::uint32_t>& conflicts) {
    const stickerdb::ImportCounts& c = plan.counts();
    QJsonObject review;
    review[QStringLiteral("new")] = static_cast<qint64>(c.newRows);
    review[QStringLiteral("updated")] = static_cast<qint64>(c.updated);
    review[QStringLiteral("unchanged")] = static_cast<qint64>(c.unchanged);
    review[QStringLiteral("skipped")] = static_cast<qint64>(c.skipped);
    QJsonArray issues;
    for (const stickerdb::ImportIssue& issue : plan.issues()) {
        issues.append(QJsonObject{{QStringLiteral("line"), static_cast<qint64>(issue.line)},
                                  {QStringLiteral("reason"), toQString(issue.reason)},
                                  {QStringLiteral("skipped"), issue.skipped}});
    }
    review[QStringLiteral("issues")] = issues;
    QJsonArray differing;
    for (const std::uint32_t serial : conflicts) {
        differing.append(static_cast<qint64>(serial));
    }
    review[QStringLiteral("keyConflicts")] = differing;
    return review;
}

Result<CommandResult> importFile(const Context& context, const ImportOptions& options) {
    if (context.stickers == nullptr) {
        return std::unexpected(
            makeError(ErrorCode::StickerDbUnavailable, "no database of saved STICKERs"));
    }
    auto text = readFile(options.file);
    if (!text) {
        return std::unexpected(std::move(text).error());
    }
    stickerdb::StickerDatabaseHost& host = context.stickers->host();
    auto planned = stickerdb::takeResult(host.run<std::shared_ptr<const stickerdb::ImportPlan>>(
        [text = std::move(*text)](stickerdb::StickerDatabase& db) {
            return db.planImport(text).get();
        }));
    if (!planned) {
        return std::unexpected(std::move(planned).error());
    }
    const std::shared_ptr<const stickerdb::ImportPlan> plan = std::move(*planned);
    const std::vector<std::uint32_t> conflicts = conflictSerials(*plan);
    std::string review = reviewText(options.file, *plan, conflicts);
    QJsonObject data;
    data[QStringLiteral("review")] = reviewJson(*plan, conflicts);
    const bool human = context.mode == OutputMode::Human;
    if (plan->counts().newRows + plan->counts().updated == 0) {
        data[QStringLiteral("imported")] = false;
        return CommandResult{.data = data,
                             .humanText = std::move(review) + "Nothing to import.\n",
                             .streamed = false};
    }
    if (!conflicts.empty() && options.keys.empty()) {
        if (human) {
            std::cout << review << std::flush;
        }
        return std::unexpected(usage(
            "The file has other keys for saved STICKERs. Give --keys file to use the file's keys "
            "(the saved key is kept as the previous key) or --keys keep to keep the saved keys.",
            std::format("{} key conflicts", conflicts.size())));
    }
    if (human) {
        std::cout << review << std::flush;
    }
    if (Status confirmed = confirmDestructive(
            context, options.yes,
            std::format("Import {} new and {} updated STICKERs into Monitor's database? "
                        "Continue? [y/N] ",
                        plan->counts().newRows, plan->counts().updated));
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    const stickerdb::KeyConflictChoice choice = options.keys == "file"
                                                    ? stickerdb::KeyConflictChoice::UseFileKeys
                                                    : stickerdb::KeyConflictChoice::KeepSavedKeys;
    auto applied = stickerdb::takeResult(
        host.run<stickerdb::ImportResult>([plan, choice](stickerdb::StickerDatabase& db) {
            return db.applyImport(plan, choice).get();
        }));
    if (!applied) {
        return std::unexpected(std::move(applied).error());
    }
    data[QStringLiteral("imported")] = true;
    data[QStringLiteral("added")] = static_cast<qint64>(applied->added);
    data[QStringLiteral("updated")] = static_cast<qint64>(applied->updated);
    data[QStringLiteral("keysChanged")] = static_cast<qint64>(applied->keysChanged);
    return CommandResult{
        .data = data,
        .humanText = std::format("Imported: {} added, {} updated; keys added or changed: {}.\n",
                                 applied->added, applied->updated, applied->keysChanged),
        .streamed = false};
}

} // namespace

void registerStickerDbCommands(CLI::App& sticker, CommandSlot& slot) {
    CLI::App* db = sticker.add_subcommand("db", "The database of saved STICKERs (keys, names)");
    db->require_subcommand(1);
    auto options = std::make_shared<ImportOptions>();
    CLI::App* import = db->add_subcommand(
        "import", "Import a key CSV (serial,name,secret_key,vendor_key,tags; the HARDWARIO Manager "
                  "export) into the database");
    import->add_option("file", options->file, "The CSV file")->required()->option_text("FILE");
    import
        ->add_option("--keys", options->keys,
                     "Where keys differ from the saved ones: file (use the file's keys) or keep")
        ->check(CLI::IsMember({"file", "keep"}))
        ->option_text("file|keep");
    import->add_flag("-y,--yes", options->yes, "Do not ask before importing");
    import->callback([&slot, options] {
        slot.command = [options](const Context& context) { return importFile(context, *options); };
    });
}

} // namespace hwio::cli
