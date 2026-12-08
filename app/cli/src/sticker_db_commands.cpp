#include "sticker_db_commands.h"

#include "cli_app.h"
#include "confirm.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"
#include "output.h"
#include "sticker_store.h"

#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>
#include <QtCore/qnamespace.h>
#include <QtTypes>

#include <CLI/CLI.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace hwio::cli {

namespace {

namespace fs = std::filesystem;
namespace db = stickerdb;

// Serials of differing keys listed in the human review (all of them in --json).
constexpr std::size_t maxListedConflicts = 20;

struct ImportOptions {
    std::string file;
    std::string keys; // "file", "keep" or "" (not given)
    bool yes = false;
};

struct ListOptions {
    std::string tag;
};

struct ShowOptions {
    std::uint32_t serial = 0;
    bool log = false;
};

struct AddOptions {
    std::uint32_t serial = 0;
    std::optional<std::string> name;
    std::vector<std::string> tags;
    std::string secretKeyFile; // a file or "-" (stdin); empty: not given
    std::string vendorKeyFile;
    bool yes = false;
};

struct RenameOptions {
    std::uint32_t serial = 0;
    std::string name;
};

struct TagOptions {
    std::uint32_t serial = 0;
    std::vector<std::string> changes; // "+T" / "-T", in the order given
};

struct DeleteOptions {
    std::vector<std::uint32_t> serials;
    bool yes = false;
};

struct ExportOptions {
    std::string file;
    bool withKeys = false;
    bool vendorKeys = false;
    bool noTags = false;
    std::string tag;
    bool force = false;
};

Error usage(std::string message, std::string detail = {}) {
    Error error = makeError(ErrorCode::UsageInvalidArgument, std::move(detail));
    setUntranslatedText(error, ErrorText::Message, std::move(message));
    return error;
}

// A serial that is not in the database (the backend's sticker.unknown_device speaks of keys).
Error notSaved(const std::string& serials) {
    Error error = makeError(ErrorCode::StickerUnknownDevice, serials);
    setUntranslatedText(error, ErrorText::Message,
                        std::format("Not a saved STICKER: {}.", serials));
    setUntranslatedText(error, ErrorText::Cause,
                        "The serial number is not in Monitor's database of saved STICKERs.");
    setUntranslatedText(error, ErrorText::Suggestion,
                        "List the saved STICKERs with `hwio sticker db list`; add one with `hwio "
                        "sticker db add SERIAL`.");
    return error;
}

Status checkSerial(std::uint32_t serial) {
    if (serial == 0) {
        return std::unexpected(usage("A STICKER serial number is not 0."));
    }
    return {};
}

Result<db::StickerDatabaseHost*> hostOf(const Context& context) {
    if (context.stickers == nullptr) {
        return std::unexpected(
            makeError(ErrorCode::StickerDbUnavailable, "no database of saved STICKERs"));
    }
    return &context.stickers->host();
}

// Runs `work` on the database thread and waits for it.
template <class T>
Result<T> onDatabase(db::StickerDatabaseHost& host,
                     std::function<Result<T>(db::StickerDatabase&)> work) {
    return db::takeResult(host.run<T>(std::move(work)));
}

Status onDatabaseStatus(db::StickerDatabaseHost& host,
                        std::function<Status(db::StickerDatabase&)> work) {
    auto done = onDatabase<bool>(host, [work = std::move(work)](db::StickerDatabase& d) {
        return work(d).transform([] { return true; });
    });
    if (!done) {
        return std::unexpected(std::move(done).error());
    }
    return {};
}

Result<std::optional<db::StickerSummary>> findSticker(db::StickerDatabaseHost& host,
                                                      std::uint32_t serial) {
    return onDatabase<std::optional<db::StickerSummary>>(
        host, [serial](db::StickerDatabase& d) { return d.find(serial).get(); });
}

// The backend says sticker.unknown_device for a serial it has no row of.
Error mapNotSaved(Error error, std::uint32_t serial) {
    return error.code == ErrorCode::StickerUnknownDevice ? notSaved(std::to_string(serial))
                                                         : std::move(error);
}

// ---- formatting (never a key) ------------------------------------------------------------------

std::string isoTime(db::TimePoint at) {
    return std::format("{:%Y-%m-%dT%H:%M:%SZ}", std::chrono::floor<std::chrono::seconds>(at));
}

QJsonValue timeJson(const std::optional<db::TimePoint>& at) {
    return at ? QJsonValue(toQString(isoTime(*at))) : QJsonValue(QJsonValue::Null);
}

std::string timeText(const std::optional<db::TimePoint>& at) {
    return at ? isoTime(*at) : std::string("-");
}

std::string_view keyStateId(db::KeyState state) {
    switch (state) {
    case db::KeyState::KeySaved:
        return "saved";
    case db::KeyState::KeyChangeNotFinished:
        return "change_not_finished";
    case db::KeyState::NoKey:
        break;
    }
    return "none";
}

std::string_view keyStateText(db::KeyState state) {
    switch (state) {
    case db::KeyState::KeySaved:
        return "key saved";
    case db::KeyState::KeyChangeNotFinished:
        return "key change not finished";
    case db::KeyState::NoKey:
        break;
    }
    return "no key";
}

std::string joined(const std::vector<std::string>& items, std::string_view separator) {
    std::string text;
    for (const std::string& item : items) {
        text += (text.empty() ? "" : std::string(separator)) + item;
    }
    return text;
}

std::string serialList(std::span<const std::uint32_t> serials) {
    std::string text;
    for (const std::uint32_t serial : serials) {
        text += (text.empty() ? "" : ", ") + std::to_string(serial);
    }
    return text;
}

QJsonArray stringsJson(const std::vector<std::string>& items) {
    QJsonArray array;
    for (const std::string& item : items) {
        array.append(toQString(item));
    }
    return array;
}

QJsonObject stickerJson(const db::StickerSummary& s) {
    QJsonObject o;
    o[QStringLiteral("serial")] = static_cast<qint64>(s.serial);
    o[QStringLiteral("name")] = toQString(s.name);
    o[QStringLiteral("tags")] = stringsJson(s.tags);
    o[QStringLiteral("keyState")] = toQString(keyStateId(s.keyState));
    o[QStringLiteral("vendorKey")] = s.hasVendorKey;
    o[QStringLiteral("firmware")] = toQString(s.firmware);
    o[QStringLiteral("configVersion")] = s.configVersion
                                             ? QJsonValue(static_cast<qint64>(*s.configVersion))
                                             : QJsonValue(QJsonValue::Null);
    o[QStringLiteral("firstSeen")] = timeJson(s.firstSeen);
    o[QStringLiteral("lastSeen")] = timeJson(s.lastSeen);
    o[QStringLiteral("lastResult")] = toQString(s.lastResult);
    o[QStringLiteral("lastResultAt")] = timeJson(s.lastResultAt);
    return o;
}

std::string keyText(const db::StickerSummary& s) {
    std::string text(keyStateText(s.keyState));
    if (s.hasVendorKey) {
        text += ", vendor key saved";
    }
    return text;
}

// "key  value" lines with aligned values.
std::string keyValues(const std::vector<std::pair<std::string, std::string>>& rows) {
    std::size_t width = 0;
    for (const auto& [key, value] : rows) {
        width = std::max(width, key.size());
    }
    std::string text;
    for (const auto& [key, value] : rows) {
        text += std::format("{:<{}}  {}\n", key, width, value);
    }
    return text;
}

// ---- list --------------------------------------------------------------------------------------

std::string listText(const std::vector<db::StickerSummary>& stickers) {
    if (stickers.empty()) {
        return "No saved STICKERs.\n";
    }
    const std::vector<std::string> header{"SERIAL", "NAME", "KEY", "FIRMWARE", "LAST SEEN", "TAGS"};
    std::vector<std::vector<std::string>> rows;
    rows.reserve(stickers.size());
    std::size_t withKey = 0;
    for (const db::StickerSummary& s : stickers) {
        if (s.keyState != db::KeyState::NoKey) {
            ++withKey;
        }
        rows.push_back({std::to_string(s.serial), s.name, std::string(keyStateText(s.keyState)),
                        s.firmware.empty() ? std::string("-") : s.firmware, timeText(s.lastSeen),
                        joined(s.tags, "; ")});
    }
    std::vector<std::size_t> widths(header.size());
    for (std::size_t c = 0; c < header.size(); ++c) {
        widths.at(c) = header.at(c).size();
        for (const auto& row : rows) {
            widths.at(c) = std::max(widths.at(c), row.at(c).size());
        }
    }
    const auto line = [&widths](const std::vector<std::string>& cells) {
        std::string text;
        for (std::size_t c = 0; c < cells.size(); ++c) {
            text += c + 1 < cells.size() ? std::format("{:<{}}  ", cells.at(c), widths.at(c))
                                         : cells.at(c);
        }
        while (!text.empty() && text.back() == ' ') {
            text.pop_back();
        }
        return text + "\n";
    };
    std::string text = line(header);
    for (const auto& row : rows) {
        text += line(row);
    }
    text += std::format("Saved STICKERs: {} (with a key: {}).\n", stickers.size(), withKey);
    return text;
}

Result<CommandResult> listStickers(const Context& context, const ListOptions& options) {
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    db::ListQuery query;
    query.tag = options.tag;
    auto listed = onDatabase<std::vector<db::StickerSummary>>(
        **host, [query](db::StickerDatabase& d) { return d.list(query).get(); });
    if (!listed) {
        return std::unexpected(std::move(listed).error());
    }
    QJsonArray stickers;
    for (const db::StickerSummary& s : *listed) {
        stickers.append(stickerJson(s));
    }
    QJsonObject data;
    data[QStringLiteral("stickers")] = stickers;
    data[QStringLiteral("count")] = static_cast<qint64>(listed->size());
    return CommandResult{.data = data, .humanText = listText(*listed), .streamed = false};
}

// ---- show --------------------------------------------------------------------------------------

std::string showText(const db::StickerSummary& s) {
    std::vector<std::pair<std::string, std::string>> rows{
        {"Serial", std::to_string(s.serial)},
        {"Name", s.name.empty() ? std::string("-") : s.name},
        {"Tags", s.tags.empty() ? std::string("-") : joined(s.tags, "; ")},
        {"Key", keyText(s)},
        {"Firmware", s.firmware.empty() ? std::string("-") : s.firmware},
        {"Configuration version",
         s.configVersion ? std::to_string(*s.configVersion) : std::string("-")},
        {"First seen", timeText(s.firstSeen)},
        {"Last seen", timeText(s.lastSeen)},
    };
    if (!s.lastResult.empty()) {
        rows.emplace_back("Last result",
                          std::format("{} ({})", s.lastResult, timeText(s.lastResultAt)));
    }
    return keyValues(rows);
}

QJsonObject changesOf(const db::LogEntry& entry) {
    QJsonParseError error{};
    const QJsonDocument document =
        QJsonDocument::fromJson(QByteArray::fromStdString(entry.changesJson), &error);
    return document.isObject() ? document.object() : QJsonObject{};
}

QJsonArray logJson(const std::vector<db::LogEntry>& log) {
    QJsonArray entries;
    for (const db::LogEntry& entry : log) {
        QJsonObject o;
        o[QStringLiteral("id")] = static_cast<qint64>(entry.id);
        o[QStringLiteral("at")] = toQString(isoTime(entry.at));
        o[QStringLiteral("kind")] = toQString(entry.kind);
        o[QStringLiteral("base")] = entry.base;
        o[QStringLiteral("changes")] = changesOf(entry);
        o[QStringLiteral("firmware")] = toQString(entry.firmware);
        o[QStringLiteral("configVersion")] =
            entry.configVersion ? QJsonValue(static_cast<qint64>(*entry.configVersion))
                                : QJsonValue(QJsonValue::Null);
        entries.append(o);
    }
    return entries;
}

std::string logText(const std::vector<db::LogEntry>& log) {
    if (log.empty()) {
        return "Change log: empty.\n";
    }
    std::string text = "Change log (oldest first):\n";
    for (const db::LogEntry& entry : log) {
        text += std::format("  {}  {}{}", isoTime(entry.at), entry.kind,
                            entry.base ? " (all settings)" : "");
        if (!entry.firmware.empty()) {
            text += std::format("  firmware {}", entry.firmware);
        }
        text += "\n";
        const QJsonObject changes = changesOf(entry);
        for (auto it = changes.begin(); it != changes.end(); ++it) {
            text += std::format("    {} = {}\n", toStdString(it.key()),
                                toStdString(it.value().toVariant().toString()));
        }
    }
    return text;
}

Result<CommandResult> showSticker(const Context& context, const ShowOptions& options) {
    if (Status ok = checkSerial(options.serial); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    auto found = findSticker(**host, options.serial);
    if (!found) {
        return std::unexpected(std::move(found).error());
    }
    if (!*found) {
        return std::unexpected(notSaved(std::to_string(options.serial)));
    }
    const db::StickerSummary& sticker = **found;
    QJsonObject data = stickerJson(sticker);
    std::string text = showText(sticker);
    if (options.log) {
        const std::uint32_t serial = options.serial;
        auto log = onDatabase<std::vector<db::LogEntry>>(
            **host, [serial](db::StickerDatabase& d) { return d.changeLog(serial).get(); });
        if (!log) {
            return std::unexpected(std::move(log).error());
        }
        data[QStringLiteral("log")] = logJson(*log);
        text += logText(*log);
    }
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
}

// ---- add ---------------------------------------------------------------------------------------

void wipe(std::string& text) noexcept {
    // Volatile writes: not optimised away as a dead store.
    const std::span<volatile char> chars(text.data(), text.size());
    for (volatile char& c : chars) {
        c = '\0';
    }
}

// A key from a file or "-" (stdin): 32 hexadecimal digits, white space around them ignored. The
// content is never quoted in an error (it may be a key with a typo).
Result<crypto::SecretKey> readKeyFile(const std::string& path, std::string_view option) {
    std::string text(maxKeyFileSize + 1, '\0');
    std::size_t length = 0;
    if (path == "-") {
        std::cin.read(text.data(), static_cast<std::streamsize>(text.size()));
        length = static_cast<std::size_t>(std::cin.gcount());
    } else {
        QFile in(toQString(path));
        if (!in.open(QIODevice::ReadOnly)) {
            return std::unexpected(
                makeError(ErrorCode::IoReadFailed,
                          std::format("{}: {}", path, toStdString(in.errorString()))));
        }
        const qint64 read = in.read(text.data(), static_cast<qint64>(text.size()));
        if (read < 0) {
            return std::unexpected(
                makeError(ErrorCode::IoReadFailed,
                          std::format("{}: {}", path, toStdString(in.errorString()))));
        }
        length = static_cast<std::size_t>(read);
    }
    const std::string source = path == "-" ? std::string("stdin") : path;
    if (length > maxKeyFileSize) {
        wipe(text);
        return std::unexpected(usage(std::format("{} {}: not a key file (larger than {} bytes).",
                                                 option, source, maxKeyFileSize)));
    }
    std::string_view content(text.data(), length);
    const auto isSpace = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
    };
    while (!content.empty() && isSpace(content.front())) {
        content.remove_prefix(1);
    }
    while (!content.empty() && isSpace(content.back())) {
        content.remove_suffix(1);
    }
    auto key = crypto::SecretKey::fromHex(content);
    wipe(text);
    if (!key) {
        return std::unexpected(usage(std::format(
            "{} {}: the file must contain one key of 32 hexadecimal digits.", option, source)));
    }
    if (key->isZero()) {
        return std::unexpected(usage(std::format(
            "{} {}: an all-zero key is the unset default and cannot be saved.", option, source)));
    }
    return key;
}

struct GivenKeys {
    std::optional<crypto::SecretKey> secret;
    std::optional<crypto::SecretKey> vendor;
};

Result<GivenKeys> readGivenKeys(const AddOptions& options) {
    if (options.secretKeyFile == "-" && options.vendorKeyFile == "-") {
        return std::unexpected(
            usage("Only one of --secret-key-file and --vendor-key-file can read stdin (-)."));
    }
    GivenKeys keys;
    if (!options.secretKeyFile.empty()) {
        auto key = readKeyFile(options.secretKeyFile, "--secret-key-file");
        if (!key) {
            return std::unexpected(std::move(key).error());
        }
        keys.secret = std::move(*key);
    }
    if (!options.vendorKeyFile.empty()) {
        auto key = readKeyFile(options.vendorKeyFile, "--vendor-key-file");
        if (!key) {
            return std::unexpected(std::move(key).error());
        }
        keys.vendor = std::move(*key);
    }
    return keys;
}

Status setKeys(db::StickerDatabaseHost& host, std::uint32_t serial, GivenKeys keys) {
    if (!keys.secret && !keys.vendor) {
        return {};
    }
    // The keys move to the database thread (SecretKey is move-only and zeroised).
    auto shared = std::make_shared<GivenKeys>(std::move(keys));
    return onDatabaseStatus(host, [serial, shared](db::StickerDatabase& d) {
        return d.setKeys(serial, std::move(shared->secret), std::move(shared->vendor)).get();
    });
}

std::vector<std::string> unitedTags(const std::vector<std::string>& saved,
                                    const std::vector<std::string>& added) {
    std::vector<std::string> tags = saved;
    for (const std::string& tag : added) {
        const QString wanted = toQString(tag).trimmed();
        const bool present = std::ranges::any_of(tags, [&wanted](const std::string& t) {
            return toQString(t).trimmed().compare(wanted, Qt::CaseInsensitive) == 0;
        });
        if (!present) {
            tags.push_back(tag);
        }
    }
    return tags;
}

Result<CommandResult> addResult(db::StickerDatabaseHost& host, std::uint32_t serial, bool created,
                                std::size_t keysGiven) {
    auto found = findSticker(host, serial);
    if (!found) {
        return std::unexpected(std::move(found).error());
    }
    if (!*found) {
        return std::unexpected(notSaved(std::to_string(serial)));
    }
    QJsonObject data = stickerJson(**found);
    data[QStringLiteral("created")] = created;
    std::string text = created ? std::format("Saved STICKER {} added", serial)
                               : std::format("Saved STICKER {} updated", serial);
    text += keysGiven == 0 ? std::string(".\n") : std::format("; keys saved: {}.\n", keysGiven);
    text += showText(**found);
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
}

Result<CommandResult> addNew(db::StickerDatabaseHost& host, const AddOptions& options,
                             GivenKeys keys) {
    const std::size_t keysGiven = (keys.secret ? 1U : 0U) + (keys.vendor ? 1U : 0U);
    db::NewSticker sticker{
        .serial = options.serial, .name = options.name.value_or(""), .tags = options.tags};
    if (Status added = onDatabaseStatus(
            host, [sticker](db::StickerDatabase& d) { return d.add(sticker).get(); });
        !added) {
        return std::unexpected(std::move(added).error());
    }
    if (Status saved = setKeys(host, options.serial, std::move(keys)); !saved) {
        // No row without the keys the user gave: take the new row back.
        const std::uint32_t serial = options.serial;
        // Best effort: the key error is what the user needs to see.
        std::ignore = onDatabase<std::size_t>(
            host, [serial](db::StickerDatabase& d) { return d.remove({serial}).get(); });
        return std::unexpected(std::move(saved).error());
    }
    return addResult(host, options.serial, true, keysGiven);
}

Result<CommandResult> addExisting(const Context& context, db::StickerDatabaseHost& host,
                                  const AddOptions& options, const db::StickerSummary& saved,
                                  GivenKeys keys) {
    const std::size_t keysGiven = (keys.secret ? 1U : 0U) + (keys.vendor ? 1U : 0U);
    if (!options.name && options.tags.empty() && keysGiven == 0) {
        return std::unexpected(usage(std::format(
            "STICKER {} is saved already. Give --name, --tag or a key file to change it.",
            options.serial)));
    }
    if (keys.secret && saved.keyState == db::KeyState::KeyChangeNotFinished) {
        return std::unexpected(usage(std::format(
            "STICKER {} has a key change that is not finished; its secret key cannot be "
            "replaced now. Place it on the reader (`hwio sticker info`) to finish the change.",
            options.serial)));
    }
    std::vector<std::string> replaced;
    if (keys.secret && saved.keyState == db::KeyState::KeySaved) {
        replaced.emplace_back("secret key");
    }
    if (keys.vendor && saved.hasVendorKey) {
        replaced.emplace_back("vendor key");
    }
    if (!replaced.empty()) {
        if (Status confirmed = confirmDestructive(
                context, options.yes,
                std::format("STICKER {} has a saved {}. Replace it with the one from the file? "
                            "The saved one is not kept. Continue? [y/N] ",
                            options.serial, joined(replaced, " and ")));
            !confirmed) {
            return std::unexpected(std::move(confirmed).error());
        }
    }
    if (Status set = setKeys(host, options.serial, std::move(keys)); !set) {
        return std::unexpected(std::move(set).error());
    }
    const std::uint32_t serial = options.serial;
    if (options.name) {
        const std::string name = *options.name;
        if (Status renamed = onDatabaseStatus(
                host,
                [serial, name](db::StickerDatabase& d) { return d.rename(serial, name).get(); });
            !renamed) {
            return std::unexpected(mapNotSaved(std::move(renamed).error(), serial));
        }
    }
    if (!options.tags.empty()) {
        const std::vector<std::string> tags = unitedTags(saved.tags, options.tags);
        if (Status tagged = onDatabaseStatus(
                host,
                [serial, tags](db::StickerDatabase& d) { return d.setTags(serial, tags).get(); });
            !tagged) {
            return std::unexpected(mapNotSaved(std::move(tagged).error(), serial));
        }
    }
    return addResult(host, serial, false, keysGiven);
}

Result<CommandResult> addSticker(const Context& context, const AddOptions& options) {
    if (Status ok = checkSerial(options.serial); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    // Both key files are read and checked before the database is touched.
    auto keys = readGivenKeys(options);
    if (!keys) {
        return std::unexpected(std::move(keys).error());
    }
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    auto found = findSticker(**host, options.serial);
    if (!found) {
        return std::unexpected(std::move(found).error());
    }
    if (!*found) {
        return addNew(**host, options, std::move(*keys));
    }
    return addExisting(context, **host, options, **found, std::move(*keys));
}

// ---- rename, tag -------------------------------------------------------------------------------

Result<CommandResult> renameSticker(const Context& context, const RenameOptions& options) {
    if (Status ok = checkSerial(options.serial); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    const std::uint32_t serial = options.serial;
    const std::string name = options.name;
    if (Status renamed = onDatabaseStatus(
            **host,
            [serial, name](db::StickerDatabase& d) { return d.rename(serial, name).get(); });
        !renamed) {
        return std::unexpected(mapNotSaved(std::move(renamed).error(), serial));
    }
    QJsonObject data;
    data[QStringLiteral("serial")] = static_cast<qint64>(serial);
    data[QStringLiteral("name")] = toQString(name);
    return CommandResult{
        .data = data,
        .humanText = name.empty() ? std::format("STICKER {} has no name now.\n", serial)
                                  : std::format("STICKER {} is now \"{}\".\n", serial, name),
        .streamed = false};
}

Result<std::vector<std::string>> changedTags(std::vector<std::string> tags,
                                             const std::vector<std::string>& changes) {
    for (const std::string& change : changes) {
        if (change.starts_with("--")) {
            return std::unexpected(
                usage(std::format("Unknown option \"{}\": give global options such as --json "
                                  "before `sticker`.",
                                  change)));
        }
        const bool add = change.starts_with('+');
        if ((!add && !change.starts_with('-')) || change.size() < 2) {
            return std::unexpected(usage(std::format(
                "\"{}\" is not a tag change: give +TAG to add a tag or -TAG to remove one.",
                change)));
        }
        const std::string tag = change.substr(1);
        const QString wanted = toQString(tag).trimmed();
        const auto same = [&wanted](const std::string& t) {
            return toQString(t).trimmed().compare(wanted, Qt::CaseInsensitive) == 0;
        };
        if (add) {
            if (!std::ranges::any_of(tags, same)) {
                tags.push_back(tag);
            }
        } else {
            std::erase_if(tags, same);
        }
    }
    return tags;
}

Result<CommandResult> tagSticker(const Context& context, const TagOptions& options) {
    if (options.serial == 0) {
        return std::unexpected(
            usage("Give the serial number of a saved STICKER and +TAG or -TAG changes."));
    }
    if (options.changes.empty()) {
        return std::unexpected(usage("Give at least one +TAG or -TAG."));
    }
    // The changes are checked before the database is opened.
    if (auto checked = changedTags({}, options.changes); !checked) {
        return std::unexpected(std::move(checked).error());
    }
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    const std::uint32_t serial = options.serial;
    auto found = findSticker(**host, serial);
    if (!found) {
        return std::unexpected(std::move(found).error());
    }
    if (!*found) {
        return std::unexpected(notSaved(std::to_string(serial)));
    }
    auto tags = changedTags((*found)->tags, options.changes);
    if (!tags) {
        return std::unexpected(std::move(tags).error());
    }
    if (Status set = onDatabaseStatus(**host,
                                      [serial, tags = *tags](db::StickerDatabase& d) {
                                          return d.setTags(serial, tags).get();
                                      });
        !set) {
        return std::unexpected(mapNotSaved(std::move(set).error(), serial));
    }
    // The tags as saved (normalised by the database).
    auto after = findSticker(**host, serial);
    if (!after) {
        return std::unexpected(std::move(after).error());
    }
    const std::vector<std::string> saved = *after ? (*after)->tags : std::vector<std::string>{};
    QJsonObject data;
    data[QStringLiteral("serial")] = static_cast<qint64>(serial);
    data[QStringLiteral("tags")] = stringsJson(saved);
    return CommandResult{.data = data,
                         .humanText =
                             std::format("Tags of STICKER {}: {}\n", serial,
                                         saved.empty() ? std::string("none") : joined(saved, "; ")),
                         .streamed = false};
}

// ---- delete ------------------------------------------------------------------------------------

std::string deleteQuestion(std::span<const std::uint32_t> serials, std::size_t withKey) {
    const std::size_t n = serials.size();
    std::string question =
        n == 1 ? std::format("Delete saved STICKER {}?", serials.front())
               : std::format("Delete {} saved STICKERs ({})?", n, serialList(serials));
    if (withKey == 0) {
        question += n == 1 ? " It has no saved key." : " None of them has a saved key.";
    } else {
        question +=
            n == 1 ? " Its keys are deleted too"
                   : std::format(" Their keys are deleted too (STICKERs with a key: {})", withKey);
        question += "; without a key a STICKER cannot be configured over NFC. Export them first "
                    "if you may need them (`hwio sticker db export FILE --with-keys`).";
    }
    return question + " Continue? [y/N] ";
}

Result<CommandResult> deleteStickers(const Context& context, const DeleteOptions& options) {
    std::vector<std::uint32_t> serials;
    for (const std::uint32_t serial : options.serials) {
        if (Status ok = checkSerial(serial); !ok) {
            return std::unexpected(std::move(ok).error());
        }
        if (std::ranges::find(serials, serial) == serials.end()) {
            serials.push_back(serial);
        }
    }
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    std::vector<std::uint32_t> missing;
    std::size_t withKey = 0;
    for (const std::uint32_t serial : serials) {
        auto found = findSticker(**host, serial);
        if (!found) {
            return std::unexpected(std::move(found).error());
        }
        if (!*found) {
            missing.push_back(serial);
        } else if ((*found)->keyState != db::KeyState::NoKey || (*found)->hasVendorKey) {
            ++withKey;
        }
    }
    if (!missing.empty()) {
        return std::unexpected(notSaved(serialList(missing))); // nothing deleted
    }
    if (Status confirmed =
            confirmDestructive(context, options.yes, deleteQuestion(serials, withKey));
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    auto removed = onDatabase<std::size_t>(
        **host, [serials](db::StickerDatabase& d) { return d.remove(serials).get(); });
    if (!removed) {
        return std::unexpected(std::move(removed).error());
    }
    QJsonArray deleted;
    for (const std::uint32_t serial : serials) {
        deleted.append(static_cast<qint64>(serial));
    }
    QJsonObject data;
    data[QStringLiteral("deleted")] = static_cast<qint64>(*removed);
    data[QStringLiteral("serials")] = deleted;
    return CommandResult{.data = data,
                         .humanText = std::format("Deleted saved STICKERs: {}.\n", *removed),
                         .streamed = false};
}

// ---- import ------------------------------------------------------------------------------------

Result<std::string> readFile(const std::string& path) {
    QFile in(QString::fromStdString(path));
    if (!in.open(QIODevice::ReadOnly)) {
        return std::unexpected(makeError(
            ErrorCode::IoReadFailed, std::format("{}: {}", path, in.errorString().toStdString())));
    }
    if (in.size() > static_cast<qint64>(db::maxImportFileSize)) {
        return std::unexpected(
            makeError(ErrorCode::StickerDbImportInvalid,
                      std::format("{}: larger than {} bytes", path, db::maxImportFileSize)));
    }
    return in.read(static_cast<qint64>(db::maxImportFileSize) + 1).toStdString();
}

std::vector<std::uint32_t> conflictSerials(const db::ImportPlan& plan) {
    std::vector<std::uint32_t> serials;
    for (const db::ImportRow& row : plan.rows()) {
        if (row.secretKeyConflict || row.vendorKeyConflict) {
            serials.push_back(row.serial);
        }
    }
    return serials;
}

// The review as text and as the "review" object of --json. Never a key.
std::string reviewText(const std::string& file, const db::ImportPlan& plan,
                       const std::vector<std::uint32_t>& conflicts) {
    const db::ImportCounts& c = plan.counts();
    std::string text = std::format("{}: new {}, updated {}, unchanged {}, skipped {}.\n", file,
                                   c.newRows, c.updated, c.unchanged, c.skipped);
    for (const db::ImportIssue& issue : plan.issues()) {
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

QJsonObject reviewJson(const db::ImportPlan& plan, const std::vector<std::uint32_t>& conflicts) {
    const db::ImportCounts& c = plan.counts();
    QJsonObject review;
    review[QStringLiteral("new")] = static_cast<qint64>(c.newRows);
    review[QStringLiteral("updated")] = static_cast<qint64>(c.updated);
    review[QStringLiteral("unchanged")] = static_cast<qint64>(c.unchanged);
    review[QStringLiteral("skipped")] = static_cast<qint64>(c.skipped);
    QJsonArray issues;
    for (const db::ImportIssue& issue : plan.issues()) {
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
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    auto text = readFile(options.file);
    if (!text) {
        return std::unexpected(std::move(text).error());
    }
    auto planned = onDatabase<std::shared_ptr<const db::ImportPlan>>(
        **host,
        [text = std::move(*text)](db::StickerDatabase& d) { return d.planImport(text).get(); });
    if (!planned) {
        return std::unexpected(std::move(planned).error());
    }
    const std::shared_ptr<const db::ImportPlan> plan = std::move(*planned);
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
    const db::KeyConflictChoice choice = options.keys == "file"
                                             ? db::KeyConflictChoice::UseFileKeys
                                             : db::KeyConflictChoice::KeepSavedKeys;
    auto applied = onDatabase<db::ImportResult>(**host, [plan, choice](db::StickerDatabase& d) {
        return d.applyImport(plan, choice).get();
    });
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

// ---- export ------------------------------------------------------------------------------------

fs::path toPath(const std::string& text) { return {toQString(text).toStdU16String()}; }

// An existing FILE is replaced only with --force, a symbolic link or a folder never (as `uicr
// read`, info_file_commands.cpp).
Status checkExportPath(const std::string& file, bool force) {
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(toPath(file), ec);
    if (!fs::exists(status)) {
        return {};
    }
    if (fs::is_symlink(status)) {
        return std::unexpected(makeError(ErrorCode::CliFileIsSymlink, file));
    }
    if (!fs::is_regular_file(status)) {
        return std::unexpected(makeError(ErrorCode::IoWriteFailed, file + ": not a regular file"));
    }
    if (!force) {
        Error error = makeError(ErrorCode::IoFileExists, file);
        setUntranslatedText(error, ErrorText::Suggestion,
                            "Give another file name, or --force to replace the file.");
        return std::unexpected(std::move(error));
    }
    return {};
}

Result<CommandResult> exportFile(const Context& context, const ExportOptions& options) {
    if (options.vendorKeys && !options.withKeys) {
        return std::unexpected(usage("--vendor-keys needs --with-keys."));
    }
    if (Status ok = checkExportPath(options.file, options.force); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    auto host = hostOf(context);
    if (!host) {
        return std::unexpected(std::move(host).error());
    }
    db::ExportOptions exportOptions{.withKeys = options.withKeys,
                                    .vendorKeys = options.vendorKeys,
                                    .tags = !options.noTags,
                                    .serials = std::nullopt};
    if (!options.tag.empty()) {
        db::ListQuery query;
        query.tag = options.tag;
        auto listed = onDatabase<std::vector<db::StickerSummary>>(
            **host, [query](db::StickerDatabase& d) { return d.list(query).get(); });
        if (!listed) {
            return std::unexpected(std::move(listed).error());
        }
        if (listed->empty()) {
            return std::unexpected(usage(std::format(
                "No saved STICKER has the tag \"{}\"; nothing was written.", options.tag)));
        }
        std::vector<std::uint32_t> serials;
        serials.reserve(listed->size());
        for (const db::StickerSummary& s : *listed) {
            serials.push_back(s.serial);
        }
        exportOptions.serials = std::move(serials);
    }
    const fs::path path = toPath(options.file);
    auto exported =
        onDatabase<db::ExportResult>(**host, [path, exportOptions](db::StickerDatabase& d) {
            return d.exportCsv(path, exportOptions).get();
        });
    if (!exported) {
        return std::unexpected(std::move(exported).error());
    }
    if (options.withKeys) {
        // Always (also with --json): stderr is not the JSON channel.
        std::cerr << std::format(
            "Warning: {} contains the secret keys in plain text. Keep it safe, and delete it "
            "when you no longer need it.\n",
            options.file);
    }
    QJsonObject data;
    data[QStringLiteral("file")] = toQString(options.file);
    data[QStringLiteral("rows")] = static_cast<qint64>(exported->rows);
    data[QStringLiteral("withKeys")] = options.withKeys;
    data[QStringLiteral("vendorKeys")] = options.vendorKeys;
    data[QStringLiteral("tags")] = !options.noTags;
    data[QStringLiteral("withSecretKey")] = static_cast<qint64>(exported->withSecretKey);
    data[QStringLiteral("completeKeyBackup")] = exported->completeKeyBackup;
    std::string text =
        std::format("Exported {} saved STICKERs to {}", exported->rows, options.file);
    text += options.withKeys ? std::format(" (secret keys: {}).\n", exported->withSecretKey)
                             : std::string(" (without keys).\n");
    if (options.withKeys && exported->completeKeyBackup) {
        text += "Every saved secret key is in this file.\n";
    }
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
}

// ---- registration ------------------------------------------------------------------------------

void registerListShow(CLI::App& dbApp, CommandSlot& slot) {
    auto list = std::make_shared<ListOptions>();
    CLI::App* listCommand = dbApp.add_subcommand(
        "list", "List the saved STICKERs: serial, name, key state, firmware, last seen, tags "
                "(never a key)");
    listCommand->add_option("--tag", list->tag, "Only STICKERs with this tag")->option_text("TAG");
    listCommand->callback([&slot, list] {
        slot.command = [list](const Context& context) { return listStickers(context, *list); };
    });

    auto show = std::make_shared<ShowOptions>();
    CLI::App* showCommand =
        dbApp.add_subcommand("show", "Show one saved STICKER: facts and key state (never a key)");
    showCommand->add_option("serial", show->serial, "Serial number")
        ->required()
        ->option_text("SERIAL");
    showCommand->add_flag("--log", show->log,
                          "Also the change log (settings read or written; never a LoRaWAN key)");
    showCommand->callback([&slot, show] {
        slot.command = [show](const Context& context) { return showSticker(context, *show); };
    });
}

void registerAdd(CLI::App& dbApp, CommandSlot& slot) {
    auto add = std::make_shared<AddOptions>();
    CLI::App* command = dbApp.add_subcommand(
        "add", "Save a STICKER, or fill in a saved one: name, tags, keys (keys only from a file "
               "or stdin)");
    command->add_option("serial", add->serial, "Serial number")->required()->option_text("SERIAL");
    command->add_option("--name", add->name, "Name")->option_text("NAME");
    command->add_option("--tag", add->tags, "Tag (repeat for more)")->option_text("TAG");
    command
        ->add_option("--secret-key-file", add->secretKeyFile,
                     "File with the secret key (32 hex digits), or - for stdin")
        ->option_text("FILE|-");
    command
        ->add_option("--vendor-key-file", add->vendorKeyFile,
                     "File with the vendor key (32 hex digits), or - for stdin")
        ->option_text("FILE|-");
    command->add_flag("-y,--yes", add->yes, "Do not ask before replacing a saved key");
    command->callback([&slot, add] {
        slot.command = [add](const Context& context) { return addSticker(context, *add); };
    });
}

void registerRenameTag(CLI::App& dbApp, CommandSlot& slot) {
    auto rename = std::make_shared<RenameOptions>();
    CLI::App* renameCommand = dbApp.add_subcommand("rename", "Rename a saved STICKER");
    renameCommand->add_option("serial", rename->serial, "Serial number")
        ->required()
        ->option_text("SERIAL");
    renameCommand->add_option("name", rename->name, "New name (\"\" clears it)")
        ->required()
        ->option_text("NAME");
    renameCommand->callback([&slot, rename] {
        slot.command = [rename](const Context& context) { return renameSticker(context, *rename); };
    });

    auto tag = std::make_shared<TagOptions>();
    CLI::App* tagCommand = dbApp.add_subcommand(
        "tag", "Add (+TAG) or remove (-TAG) tags of a saved STICKER, in the order given");
    tagCommand->add_option("serial", tag->serial, "Serial number")->option_text("SERIAL");
    // "-TAG" looks like an option to CLI11: every change is taken as an extra argument of this
    // command (in the order given), so it must not fall through to the parent commands, and the
    // command has no help flag of its own ("-home" would be -h): `-h` / `--help` alone are
    // answered by the command.
    tagCommand->set_help_flag();
    tagCommand->allow_extras();
    tagCommand->fallthrough(false);
    tagCommand->callback([&slot, tag, tagCommand] {
        tag->changes = tagCommand->remaining();
        if (std::ranges::any_of(tag->changes, [](const std::string& change) {
                return change == "-h" || change == "--help";
            })) {
            slot.command = [help = tagCommand->help() +
                                   "\nChanges: +TAG adds TAG, -TAG removes it (any case). Give "
                                   "global options such as --json before `sticker`.\n"](
                               const Context&) -> Result<CommandResult> {
                return CommandResult{.data = QJsonObject{}, .humanText = help, .streamed = false};
            };
            return;
        }
        slot.command = [tag](const Context& context) { return tagSticker(context, *tag); };
    });
}

void registerDelete(CLI::App& dbApp, CommandSlot& slot) {
    auto remove = std::make_shared<DeleteOptions>();
    CLI::App* command = dbApp.add_subcommand(
        "delete", "Delete saved STICKERs with their keys, tags and change log (asks first)");
    command->add_option("serials", remove->serials, "Serial numbers")
        ->required()
        ->option_text("SERIAL...");
    command->add_flag("-y,--yes", remove->yes, "Do not ask before deleting");
    command->callback([&slot, remove] {
        slot.command = [remove](const Context& context) {
            return deleteStickers(context, *remove);
        };
    });
}

void registerImportExport(CLI::App& dbApp, CommandSlot& slot) {
    auto options = std::make_shared<ImportOptions>();
    CLI::App* import = dbApp.add_subcommand(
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

    auto out = std::make_shared<ExportOptions>();
    CLI::App* exportCommand = dbApp.add_subcommand(
        "export", "Export the saved STICKERs as a CSV (the HARDWARIO Manager's format)");
    exportCommand->add_option("file", out->file, "The CSV file to write")
        ->required()
        ->option_text("FILE");
    exportCommand->add_flag("--with-keys", out->withKeys,
                            "Include the secret keys - in plain text: keep the file safe");
    exportCommand->add_flag("--vendor-keys", out->vendorKeys,
                            "Include the vendor keys too (needs --with-keys)");
    exportCommand->add_flag("--no-tags", out->noTags, "Leave the tags out");
    exportCommand->add_option("--tag", out->tag, "Only STICKERs with this tag")->option_text("TAG");
    exportCommand->add_flag("--force", out->force, "Replace FILE if it exists");
    exportCommand->callback([&slot, out] {
        slot.command = [out](const Context& context) { return exportFile(context, *out); };
    });
}

} // namespace

void registerStickerDbCommands(CLI::App& sticker, CommandSlot& slot) {
    CLI::App* dbApp = sticker.add_subcommand("db", "The database of saved STICKERs (keys, names)");
    dbApp->require_subcommand(1);
    registerListShow(*dbApp, slot);
    registerAdd(*dbApp, slot);
    registerRenameTag(*dbApp, slot);
    registerDelete(*dbApp, slot);
    registerImportExport(*dbApp, slot);
}

} // namespace hwio::cli
