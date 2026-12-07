// CSV import and export of saved STICKERs (plan 0068 step B5, ADR-0467). The first part ports the
// 22 cases of the Manager's sticker_inventory_csv_test.dart (read 2026-12-04) to the database:
// its build* cases become exports, its parse* cases imports into a database. The second part
// covers the Monitor rules: the review, key conflicts (use the file's / keep the saved keys,
// replaced key kept as the previous key), empty cells never erasing, tags united, unfinished key
// changes, the export choices and the last-export bookkeeping.

#include "hwio/core/error.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"
#include "test_support.h"

#include <QByteArray>

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::stickerdb::test {
namespace {

namespace fs = std::filesystem;
using Table = std::vector<std::vector<std::string>>;

// The Manager test's key ('abcdef0123456789abcdef0123456789').
constexpr std::string_view key = keyC;

class CsvTest : public DatabaseTest {
protected:
    void SetUp() override {
        DatabaseTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        m_db = openOk();
        ASSERT_TRUE(m_db);
    }

    StickerDatabase& db() { return *m_db; }
    void closeDb() { m_db.reset(); }

    void addRow(std::uint32_t serial, std::string name = {},
                std::optional<std::string_view> secret = std::nullopt,
                std::optional<std::string_view> vendor = std::nullopt,
                std::vector<std::string> tags = {}) {
        ASSERT_TRUE(isOk(get(db().add(newSticker(serial, std::move(name), std::move(tags))))));
        if (secret || vendor) {
            std::optional<crypto::SecretKey> s;
            std::optional<crypto::SecretKey> v;
            if (secret) {
                s = keyOf(*secret);
            }
            if (vendor) {
                v = keyOf(*vendor);
            }
            ASSERT_TRUE(isOk(get(db().setKeys(serial, std::move(s), std::move(v)))));
        }
    }

    std::string exportText(ExportOptions options) {
        const fs::path path = dir().parent_path() / "export.csv";
        auto result = get(db().exportCsv(path, std::move(options)));
        EXPECT_TRUE(result) << (result ? "" : result.error().detail);
        return readFile(path).toStdString();
    }

    static Table decode(std::string_view text) {
        Table table;
        auto records = sticker::formats::decodeCsv(text, 1000);
        EXPECT_TRUE(records);
        for (auto& record : *records) {
            table.push_back(record.fields);
        }
        return table;
    }

    std::shared_ptr<const ImportPlan> plan(std::string text) {
        auto planned = get(db().planImport(std::move(text)));
        EXPECT_TRUE(planned) << (planned ? "" : planned.error().detail);
        return planned ? *planned : nullptr;
    }

    // Plans and applies with the choice; returns the plan (for its review).
    std::shared_ptr<const ImportPlan>
    import(std::string text, KeyConflictChoice choice = KeyConflictChoice::UseFileKeys) {
        auto planned = plan(std::move(text));
        if (planned) {
            auto applied = get(db().applyImport(planned, choice));
            EXPECT_TRUE(applied) << (applied ? "" : applied.error().detail);
        }
        return planned;
    }

    StickerSummary row(std::uint32_t serial) {
        auto found = get(db().find(serial));
        EXPECT_TRUE(found && *found) << serial;
        return found && *found ? **found : StickerSummary{};
    }

    sticker::DeviceKeys keys(std::uint32_t serial) {
        auto found = get(db().findKeys(serial));
        EXPECT_TRUE(found && *found) << serial;
        return found && *found ? std::move(**found) : sticker::DeviceKeys{};
    }

    std::vector<std::uint32_t> serials() {
        std::vector<std::uint32_t> out;
        for (const StickerSummary& s : get(db().list()).value()) {
            out.push_back(s.serial);
        }
        return out;
    }

private:
    std::unique_ptr<StickerDatabase> m_db;
};

ExportOptions withKeysNoTags() { return exportOptions(true, false, false); }

// ---- Manager: buildSavedStickersCsv (6) --------------------------------------------------------

TEST_F(CsvTest, ManagerBuildEmitsSerialNameAndSecretKeyColumns) {
    addRow(123, "Kitchen", key);
    addRow(7);
    EXPECT_EQ(decode(exportText(withKeysNoTags())), (Table{{"serial", "name", "secret_key"},
                                                           {"7", "", ""},
                                                           {"123", "Kitchen", std::string(key)}}));
}

TEST_F(CsvTest, ManagerBuildQuotesANameContainingAComma) {
    addRow(1, "Wing A, room 3");
    EXPECT_NE(exportText(exportOptions(false)).find("\"Wing A, room 3\""), std::string::npos);
}

TEST_F(CsvTest, ManagerBuildVendorVariantAddsVendorKeyColumn) {
    addRow(123, "Kitchen", key, key);
    addRow(7);
    EXPECT_EQ(decode(exportText(exportOptions(true, true, false))),
              (Table{{"serial", "name", "secret_key", "vendor_key"},
                     {"7", "", "", ""},
                     {"123", "Kitchen", std::string(key), std::string(key)}}));
}

TEST_F(CsvTest, ManagerBuildIncludeTagsAppendsTrailingTagsColumn) {
    addRow(123, "Kitchen", key, std::nullopt, {"a", "b"});
    addRow(7);
    EXPECT_EQ(decode(exportText(exportOptions(true, false, true))),
              (Table{{"serial", "name", "secret_key", "tags"},
                     {"7", "", "", ""},
                     {"123", "Kitchen", std::string(key), "a;b"}}));
}

TEST_F(CsvTest, ManagerBuildIncludeTagsOnVendorVariantPutsTagsLast) {
    addRow(123, {}, key, key, {"q3"});
    const Table table = decode(exportText(exportOptions(true, true, true)));
    EXPECT_EQ(table.front(),
              (std::vector<std::string>{"serial", "name", "secret_key", "vendor_key", "tags"}));
    EXPECT_EQ(table.at(1).back(), "q3");
}

TEST_F(CsvTest, ManagerBuildNoTagsColumnUnlessIncludeTags) {
    addRow(1, {}, std::nullopt, std::nullopt, {"x"});
    EXPECT_EQ(decode(exportText(exportOptions(false, false, false))).front(),
              (std::vector<std::string>{"serial", "name", "secret_key"}));
}

// ---- Manager: parseSavedStickersCsv (16) -------------------------------------------------------

TEST_F(CsvTest, ManagerParseSerialNameAndSecretRegardlessOfColumnOrder) {
    const auto p = import("name,secret_key,serial\nKitchen," + std::string(key) + ",123\n");
    ASSERT_TRUE(p);
    EXPECT_TRUE(p->issues().empty());
    ASSERT_EQ(serials(), (std::vector<std::uint32_t>{123}));
    EXPECT_EQ(row(123).name, "Kitchen");
    EXPECT_EQ(hexOf(keys(123).secretKey), key);
    EXPECT_TRUE(row(123).tags.empty());
}

TEST_F(CsvTest, ManagerParseBlankNameKeepsTheExistingName) {
    addRow(55, "Existing");
    const auto p = import("serial,name\n55,\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(p->rows().front().name, "");
    EXPECT_EQ(row(55).name, "Existing");
}

TEST_F(CsvTest, ManagerParseOptionalVendorKeyColumn) {
    const auto p = import("serial,name,vendor_key\n123,Kitchen," + std::string(key) + "\n");
    ASSERT_TRUE(p);
    EXPECT_TRUE(p->issues().empty());
    const auto k = keys(123);
    EXPECT_EQ(hexOf(k.vendorKey), key);
    EXPECT_FALSE(k.secretKey);
}

TEST_F(CsvTest, ManagerParseReadsAndNormalisesTags) {
    import("serial,tags\n10,\"b;A;a; ;c\"\n");
    EXPECT_EQ(row(10).tags, (std::vector<std::string>{"A", "b", "c"}));
}

TEST_F(CsvTest, ManagerParseEmptyTagsCellYieldsNoTags) {
    import("serial,tags\n10,\n");
    EXPECT_TRUE(row(10).tags.empty());
}

TEST_F(CsvTest, ManagerParseDropsMalformedVendorKeyButImportsTheSticker) {
    const auto p = import("serial,vendor_key\n55,nothex\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(serials(), (std::vector<std::uint32_t>{55}));
    EXPECT_FALSE(keys(55).vendorKey);
    EXPECT_FALSE(p->issues().empty());
}

TEST_F(CsvTest, ManagerParseSkipsInvalidSerialWithAWarning) {
    const auto p = import("serial,name\nabc,Bad\n10,Good\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(serials(), (std::vector<std::uint32_t>{10}));
    ASSERT_EQ(p->issues().size(), 1U);
    EXPECT_TRUE(p->issues().front().skipped);
    EXPECT_EQ(p->issues().front().line, 2U);
    EXPECT_EQ(p->counts().skipped, 1U);
}

TEST_F(CsvTest, ManagerParseSkipsDuplicateSerialKeepingTheFirst) {
    const auto p = import("serial,name\n10,First\n10,Second\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(row(10).name, "First");
    ASSERT_EQ(p->issues().size(), 1U);
    EXPECT_EQ(p->issues().front().line, 3U);
    EXPECT_TRUE(p->issues().front().skipped);
}

TEST_F(CsvTest, ManagerParseDropsMalformedSecretButImportsTheSticker) {
    const auto p = import("serial,secret_key\n10,not-a-key\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(serials(), (std::vector<std::uint32_t>{10}));
    EXPECT_FALSE(keys(10).secretKey);
    ASSERT_EQ(p->issues().size(), 1U);
    EXPECT_FALSE(p->issues().front().skipped);
}

TEST_F(CsvTest, ManagerParseDropsAllZeroSecretKeyWithAWarning) {
    const auto p = import("serial,secret_key\n10," + std::string(32, '0') + "\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(serials(), (std::vector<std::uint32_t>{10}));
    EXPECT_FALSE(keys(10).secretKey);
    EXPECT_EQ(p->issues().size(), 1U);
}

TEST_F(CsvTest, ManagerParseKeepsAllZeroVendorKey) {
    const auto p = import("serial,vendor_key\n10," + std::string(32, '0') + "\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(hexOf(keys(10).vendorKey), std::string(32, '0'));
    EXPECT_TRUE(p->issues().empty());
}

TEST_F(CsvTest, ManagerParseNormalisesSeparatedUpperCaseSecretKey) {
    import("serial,secret_key\n10,ABCDEF01 23456789 ABCDEF01 23456789\n");
    EXPECT_EQ(hexOf(keys(10).secretKey), key);
}

TEST_F(CsvTest, ManagerParseIgnoresBlankLines) {
    import("serial,name\n\n10,A\n\n");
    EXPECT_EQ(serials(), (std::vector<std::uint32_t>{10}));
}

TEST_F(CsvTest, ManagerParseMissingSerialColumnImportsNothing) {
    // The Manager returns a noSerialColumn warning; Monitor refuses the file as a whole.
    auto planned = get(db().planImport("name,secret_key\nKitchen," + std::string(key) + "\n"));
    ASSERT_FALSE(planned);
    EXPECT_EQ(planned.error().code, ErrorCode::StickerDbImportInvalid);
    EXPECT_NE(planned.error().cause.find("serial"), std::string::npos);
    EXPECT_TRUE(serials().empty());
}

TEST_F(CsvTest, ManagerParseRoundTripsAnExport) {
    addRow(123, "Wing A, room 3", key);
    addRow(7);
    const std::string text = exportText(withKeysNoTags());
    ASSERT_TRUE(isOk(get(db().remove({7, 123}))));
    const auto p = import(text);
    ASSERT_TRUE(p);
    EXPECT_TRUE(p->issues().empty());
    EXPECT_EQ(serials(), (std::vector<std::uint32_t>{7, 123}));
    EXPECT_EQ(row(123).name, "Wing A, room 3");
    EXPECT_EQ(hexOf(keys(123).secretKey), key);
    EXPECT_EQ(row(7).name, "");
    EXPECT_FALSE(keys(7).secretKey);
}

TEST_F(CsvTest, ManagerParseRoundTripsTagsOrderStable) {
    addRow(123, "Front door", key, std::nullopt, {"warehouse-A", "installed", "q3"});
    const std::string text = exportText(exportOptions(true, false, true));
    ASSERT_TRUE(isOk(get(db().remove({123}))));
    const auto p = import(text);
    ASSERT_TRUE(p);
    EXPECT_TRUE(p->issues().empty());
    EXPECT_EQ(row(123).tags, (std::vector<std::string>{"installed", "q3", "warehouse-A"}));
}

// ---- Monitor: review and apply ------------------------------------------------------------------

TEST_F(CsvTest, ReviewCountsNewUpdatedUnchangedAndConflicts) {
    addRow(1, "Same", keyA);
    addRow(2, "Old name");
    addRow(3, {}, keyA);
    const auto p = plan("serial,name,secret_key\n"
                        "1,Same," +
                        std::string(keyA) +
                        "\n"
                        "2,New name,\n"
                        "3,," +
                        std::string(keyB) +
                        "\n"
                        "4,Fresh,\n"
                        "x,bad,\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(p->counts().newRows, 1U);
    EXPECT_EQ(p->counts().updated, 2U);
    EXPECT_EQ(p->counts().unchanged, 1U);
    EXPECT_EQ(p->counts().skipped, 1U);
    EXPECT_EQ(p->counts().keyConflicts, 1U);
    ASSERT_EQ(p->rows().size(), 4U);
    EXPECT_EQ(p->rows()[2].serial, 3U);
    EXPECT_EQ(p->rows()[2].line, 4U);
    EXPECT_TRUE(p->rows()[2].secretKeyConflict);
    EXPECT_EQ(p->rows()[3].kind, ImportRowKind::New);
    // Nothing is stored before apply.
    EXPECT_EQ(serials(), (std::vector<std::uint32_t>{1, 2, 3}));
    EXPECT_EQ(row(2).name, "Old name");
}

TEST_F(CsvTest, UseFileKeysKeepsTheReplacedKeyAsPrevious) {
    addRow(3, {}, keyA, keyA);
    import("serial,secret_key,vendor_key\n3," + std::string(keyB) + "," + std::string(keyB) + "\n",
           KeyConflictChoice::UseFileKeys);
    const auto k = keys(3);
    EXPECT_EQ(hexOf(k.secretKey), keyB);
    EXPECT_EQ(hexOf(k.previousSecretKey), keyA);
    EXPECT_EQ(hexOf(k.vendorKey), keyB);
    EXPECT_EQ(row(3).keyState, KeyState::KeyChangeNotFinished);
}

TEST_F(CsvTest, KeepSavedKeysChangesNoKeyButStillMergesTheRest) {
    addRow(3, "Old", keyA, keyA, {"x"});
    import("serial,name,secret_key,vendor_key,tags\n3,New," + std::string(keyB) + "," +
               std::string(keyB) + ",y\n",
           KeyConflictChoice::KeepSavedKeys);
    const auto k = keys(3);
    EXPECT_EQ(hexOf(k.secretKey), keyA);
    EXPECT_FALSE(k.previousSecretKey);
    EXPECT_EQ(hexOf(k.vendorKey), keyA);
    EXPECT_EQ(row(3).name, "New");
    EXPECT_EQ(row(3).tags, (std::vector<std::string>{"x", "y"}));
}

TEST_F(CsvTest, EmptyCellsNeverEraseAndMissingKeysAreAdded) {
    addRow(1, "Keep", keyA, std::nullopt, {"t"});
    addRow(2, "Two");
    import("serial,name,secret_key,vendor_key,tags\n1,,,,\n2,,," + std::string(keyB) + ",\n");
    EXPECT_EQ(row(1).name, "Keep");
    EXPECT_EQ(hexOf(keys(1).secretKey), keyA);
    EXPECT_EQ(row(1).tags, (std::vector<std::string>{"t"}));
    EXPECT_EQ(hexOf(keys(2).vendorKey), keyB);
    EXPECT_EQ(row(2).name, "Two");
}

TEST_F(CsvTest, UnfinishedKeyChangeKeepsTheSavedKeys) {
    addRow(1, {}, keyA);
    ASSERT_TRUE(isOk(get(db().stageNewSecret(1, keyOf(keyB)))));
    const auto p = import("serial,secret_key\n1," + std::string(keyC) + "\n");
    ASSERT_TRUE(p);
    EXPECT_TRUE(p->rows().front().keyChangeNotFinished);
    EXPECT_EQ(p->issues().size(), 1U);
    const auto k = keys(1);
    EXPECT_EQ(hexOf(k.secretKey), keyB);
    EXPECT_EQ(hexOf(k.previousSecretKey), keyA);
}

TEST_F(CsvTest, ImportUpToTheBoundOf100000Stickers) {
    std::string text = "serial,name\n";
    text.reserve(maxStickers * 16);
    for (std::uint32_t serial = 1; serial <= maxStickers; ++serial) {
        text += std::to_string(serial) + ",n\n";
    }
    const auto p = import(text);
    ASSERT_TRUE(p);
    EXPECT_EQ(p->counts().newRows, maxStickers);
    EXPECT_EQ(get(db().info())->stickers, maxStickers);
    auto over = get(db().planImport("serial\n200000\n"));
    ASSERT_TRUE(isOk(over));
    auto applied = get(db().applyImport(*over, KeyConflictChoice::UseFileKeys));
    ASSERT_FALSE(applied);
    EXPECT_EQ(applied.error().code, ErrorCode::StickerDbImportInvalid);
}

TEST_F(CsvTest, TagsBeyondTheBoundAreNotAdded) {
    std::vector<std::string> tags;
    tags.reserve(30);
    for (int i = 0; i < 30; ++i) {
        tags.push_back("s" + std::to_string(i));
    }
    addRow(1, {}, std::nullopt, std::nullopt, tags);
    const auto p = import("serial,tags\n1,a;b;c;d\n");
    ASSERT_TRUE(p);
    EXPECT_EQ(p->issues().size(), 1U);
    EXPECT_EQ(row(1).tags.size(), 30U);
}

TEST_F(CsvTest, ImportOfAFileWithKeysNeedsTheMasterKeyButKeylessFilesDoNot) {
    addRow(1, {}, keyA);
    closeDb();
    store().setAvailable(false);
    auto locked = openOk();
    ASSERT_TRUE(locked);
    auto withKeys = get(locked->planImport("serial,secret_key\n2," + std::string(keyB) + "\n"));
    ASSERT_FALSE(withKeys);
    EXPECT_EQ(withKeys.error().code, ErrorCode::StickerDbKeyUnavailable);
    auto keyless = get(locked->planImport("serial,name\n2,Two\n"));
    ASSERT_TRUE(keyless);
    ASSERT_TRUE(isOk(get(locked->applyImport(*keyless, KeyConflictChoice::KeepSavedKeys))));
    EXPECT_EQ(get(locked->list())->size(), 2U);
}

// ---- Monitor: export ----------------------------------------------------------------------------

TEST_F(CsvTest, ExportWithoutKeysContainsNoKey) {
    addRow(1, "A", keyA, keyB);
    ASSERT_TRUE(isOk(get(db().stageNewSecret(1, keyOf(keyC)))));
    const std::string text = exportText(exportOptions(false, true, true));
    for (const std::string_view k : {keyA, keyB, keyC}) {
        EXPECT_EQ(text.find(k), std::string::npos);
    }
    EXPECT_EQ(decode(text).front(),
              (std::vector<std::string>{"serial", "name", "secret_key", "tags"}));
#ifndef _WIN32
    EXPECT_EQ(fs::status(dir().parent_path() / "export.csv").permissions() & fs::perms::all,
              fs::perms::owner_read | fs::perms::owner_write);
#endif
}

TEST_F(CsvTest, PreviousKeyIsExportedOnlyWithKeysAndOnlyForUnfinishedChanges) {
    addRow(1, {}, keyA);
    addRow(2, {}, keyB);
    ASSERT_TRUE(isOk(get(db().stageNewSecret(1, keyOf(keyC)))));
    EXPECT_EQ(decode(exportText(withKeysNoTags())),
              (Table{{"serial", "name", "secret_key", "previous_secret_key"},
                     {"1", "", std::string(keyC), std::string(keyA)},
                     {"2", "", std::string(keyB), ""}}));
    ASSERT_TRUE(isOk(get(db().commitNewSecret(1))));
    EXPECT_EQ(decode(exportText(withKeysNoTags())).front(),
              (std::vector<std::string>{"serial", "name", "secret_key"}));
    // Import of an export with an unfinished change restores it into an empty database.
    ASSERT_TRUE(isOk(get(db().stageNewSecret(2, keyOf(keyA)))));
    const std::string text = exportText(withKeysNoTags());
    ASSERT_TRUE(isOk(get(db().remove({1, 2}))));
    import(text);
    EXPECT_EQ(hexOf(keys(2).previousSecretKey), keyB);
    EXPECT_EQ(hexOf(keys(2).secretKey), keyA);
}

TEST_F(CsvTest, ExportSelectionAndLastExportBookkeeping) {
    addRow(1, {}, keyA);
    addRow(2, {}, keyB);
    addRow(3);
    EXPECT_EQ(get(db().info())->keysChangedSinceExport, 2U);
    EXPECT_FALSE(get(db().info())->lastExportWithKeys);
    // A selection that leaves out a key is not a backup.
    const fs::path path = dir().parent_path() / "part.csv";
    auto part = get(
        db().exportCsv(path, exportOptions(true, false, true, std::vector<std::uint32_t>{1, 3})));
    ASSERT_TRUE(part);
    EXPECT_EQ(part->rows, 2U);
    EXPECT_FALSE(part->completeKeyBackup);
    EXPECT_EQ(get(db().info())->keysChangedSinceExport, 2U);
    // Without keys neither.
    exportText(exportOptions(false));
    EXPECT_FALSE(get(db().info())->lastExportWithKeys);
    auto all = get(db().exportCsv(path, exportOptions(true, false, true)));
    ASSERT_TRUE(all);
    EXPECT_TRUE(all->completeKeyBackup);
    EXPECT_EQ(all->withSecretKey, 2U);
    const auto info = get(db().info()).value();
    EXPECT_EQ(info.keysChangedSinceExport, 0U);
    ASSERT_TRUE(info.lastExportWithKeys);
    // A vendor key left out keeps the reminder.
    ASSERT_TRUE(isOk(get(db().setKeys(3, std::nullopt, keyOf(keyC)))));
    EXPECT_FALSE(get(db().exportCsv(path, exportOptions(true, false, true)))->completeKeyBackup);
    EXPECT_TRUE(get(db().exportCsv(path, exportOptions(true, true, true)))->completeKeyBackup);
}

} // namespace
} // namespace hwio::stickerdb::test
