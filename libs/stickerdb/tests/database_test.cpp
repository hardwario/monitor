// StickerDatabase without keys (plan 0068 step B2, ADR-0463, ADR-0466): files and permissions,
// schema and migrations, damaged and newer files, two connections and two processes, the busy
// timeout, CRUD, tags, bounds, recordRead / recordResult, the change log and its retention.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"
#include "test_support.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QVariant>

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <future>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#ifndef HWIO_STICKERDB_CHILD
#error "HWIO_STICKERDB_CHILD must be defined (libs/stickerdb/tests/CMakeLists.txt)"
#endif

namespace hwio::stickerdb::test {
namespace {

namespace fs = std::filesystem;
using std::chrono::milliseconds;

sticker::proto::ConfigValues
configWith(std::initializer_list<std::pair<const char*, const char*>> values) {
    sticker::proto::ConfigValues config;
    for (const auto& [key, text] : values) {
        const sticker::Setting* setting = sticker::findSetting(key);
        EXPECT_NE(setting, nullptr) << key;
        if (setting == nullptr || !setting->group) {
            continue;
        }
        auto value = sticker::parseSettingValue(*setting, text);
        EXPECT_TRUE(value) << key;
        if (value) {
            config.set(*setting->group, setting->field, *value);
        }
    }
    return config;
}

sticker::proto::BasicInfo basic(std::uint32_t serial, std::uint32_t patch = 0) {
    return sticker::proto::BasicInfo{.serialNumber = serial,
                                     .nonceCounter = 1,
                                     .configVersion = 2,
                                     .fwMajor = 2,
                                     .fwMinor = 0,
                                     .fwPatch = patch};
}

TEST_F(DatabaseTest, CreatesFilesWithOwnerOnlyPermissionsAndWal) {
    auto db = openOk();
    ASSERT_TRUE(db);
    ASSERT_TRUE(isOk(get(db->add(newSticker(1, "A")))));
    EXPECT_TRUE(fs::exists(file()));
#ifndef _WIN32
    const auto mode = [](const fs::path& p) {
        return fs::status(p).permissions() & fs::perms::all;
    };
    EXPECT_EQ(mode(dir()), fs::perms::owner_all);
    EXPECT_EQ(mode(file()), fs::perms::owner_read | fs::perms::owner_write);
    const fs::path wal = file().string() + "-wal";
    ASSERT_TRUE(fs::exists(wal));
    EXPECT_EQ(mode(wal), fs::perms::owner_read | fs::perms::owner_write);
#endif
    RawConnection raw(file());
    ASSERT_TRUE(raw.isOpen());
    EXPECT_EQ(raw.value(QStringLiteral("PRAGMA journal_mode")).toString(), QStringLiteral("wal"));
    EXPECT_EQ(
        raw.value(QStringLiteral("SELECT value FROM meta WHERE key = 'schema_version'")).toString(),
        QStringLiteral("1"));
    auto info = get(db->info());
    ASSERT_TRUE(info);
    EXPECT_EQ(info->schemaVersion, 1);
    EXPECT_EQ(info->stickers, 1U);
    EXPECT_FALSE(info->databaseId.empty());
}

TEST_F(DatabaseTest, ReopenKeepsDatabaseIdAndRows) {
    std::string id;
    {
        auto db = openOk();
        ASSERT_TRUE(isOk(get(db->add(newSticker(7, "Kitchen", {"b", "A"})))));
        id = get(db->info())->databaseId;
    }
    auto db = openOk();
    EXPECT_EQ(get(db->info())->databaseId, id);
    const StickerSummary found = rowOf(*db, 7);
    EXPECT_EQ(found.name, "Kitchen");
    EXPECT_EQ(found.tags, (std::vector<std::string>{"A", "b"}));
}

TEST_F(DatabaseTest, DamagedFileIsReportedAndNeverOverwritten) {
    fs::create_directories(dir());
    QByteArray garbage(4096, 'x');
    garbage.replace(0, 6, "broken");
    {
        QFile f(QString::fromStdString(file().string()));
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write(garbage);
    }
    auto db = open();
    ASSERT_FALSE(db);
    EXPECT_EQ(db.error().code, ErrorCode::StickerDbUnavailable);
    EXPECT_EQ(readFile(file()), garbage);
    EXPECT_EQ(store().size(), 0U);
}

TEST_F(DatabaseTest, NewerSchemaIsRefusedWithUpdateAdvice) {
    {
        ASSERT_TRUE(openOk());
    }
    {
        RawConnection raw(file());
        ASSERT_TRUE(
            raw.exec(QStringLiteral("UPDATE meta SET value = '2' WHERE key = 'schema_version'")));
    }
    auto db = open();
    ASSERT_FALSE(db);
    EXPECT_EQ(db.error().code, ErrorCode::StickerDbUnavailable);
    EXPECT_NE(db.error().detail.find("newer"), std::string::npos);
    EXPECT_EQ(db.error().suggestionEn, "Update HARDWARIO Monitor.");
    RawConnection raw(file());
    EXPECT_EQ(
        raw.value(QStringLiteral("SELECT value FROM meta WHERE key = 'schema_version'")).toString(),
        QStringLiteral("2"));
}

TEST_F(DatabaseTest, TwoConnectionsSeeEachOthersWrites) {
    auto first = openOk();
    auto second = openOk();
    ASSERT_TRUE(first && second);
    std::vector<std::future<Status>> writes;
    for (std::uint32_t i = 1; i <= 20; ++i) {
        writes.push_back((i % 2 == 0 ? first : second)->add(newSticker(i)));
    }
    for (auto& write : writes) {
        EXPECT_TRUE(write.get());
    }
    EXPECT_EQ(get(first->list())->size(), 20U);
    EXPECT_EQ(get(second->list())->size(), 20U);
    EXPECT_EQ(get(first->info())->databaseId, get(second->info())->databaseId);
}

TEST_F(DatabaseTest, TwoProcessesWriteTheSameFile) {
    {
        ASSERT_TRUE(openOk(Keychain::None));
    }
    QProcess child;
    child.start(QStringLiteral(HWIO_STICKERDB_CHILD),
                {QStringLiteral("writer"), QString::fromStdString(dir().string()),
                 QStringLiteral("1000"), QStringLiteral("200")});
    ASSERT_TRUE(child.waitForStarted(10000));
    auto db = openOk(Keychain::None);
    for (std::uint32_t i = 1; i <= 200; ++i) {
        ASSERT_TRUE(isOk(get(db->add(newSticker(i)))) << i);
    }
    ASSERT_TRUE(child.waitForFinished(60000));
    EXPECT_EQ(child.exitCode(), 0) << child.readAllStandardError().toStdString();
    EXPECT_EQ(get(db->list())->size(), 400U);
}

TEST_F(DatabaseTest, WriteWaitsForTheBusyTimeoutThenReportsBusy) {
    auto db = open(Keychain::Fake, {}, milliseconds(300));
    ASSERT_TRUE(db);
    RawConnection raw(file());
    ASSERT_TRUE(raw.exec(QStringLiteral("BEGIN IMMEDIATE")));
    const auto start = std::chrono::steady_clock::now();
    auto added = get((*db)->add(newSticker(5)));
    const auto waited = std::chrono::steady_clock::now() - start;
    ASSERT_FALSE(added);
    EXPECT_EQ(added.error().code, ErrorCode::StickerDbBusy);
    EXPECT_GE(waited, milliseconds(250));
    // Reading still works while another process writes (WAL).
    EXPECT_TRUE(isOk(get((*db)->list())));
    ASSERT_TRUE(raw.exec(QStringLiteral("ROLLBACK")));
    EXPECT_TRUE(isOk(get((*db)->add(newSticker(5)))));
}

TEST_F(DatabaseTest, CrudAndErrors) {
    auto db = openOk();
    EXPECT_TRUE(isOk(get(db->add(newSticker(10, "  Front door  ")))));
    EXPECT_EQ(rowOf(*db, 10).name, "Front door");
    auto dup = get(db->add(newSticker(10)));
    ASSERT_FALSE(dup);
    EXPECT_EQ(dup.error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_EQ(get(db->add(newSticker(0))).error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_TRUE(isOk(get(db->rename(10, "Back door"))));
    EXPECT_EQ(rowOf(*db, 10).name, "Back door");
    EXPECT_EQ(get(db->rename(11, "x")).error().code, ErrorCode::StickerUnknownDevice);
    EXPECT_EQ(get(db->rename(10, std::string(300, 'n'))).error().code,
              ErrorCode::UsageInvalidArgument);
    EXPECT_EQ(get(db->rename(10, "a\nb")).error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_EQ(get(db->remove({10, 11})).value(), 1U);
    EXPECT_FALSE(get(db->find(10))->has_value());
}

TEST_F(DatabaseTest, TagsAreNormalisedAndBounded) {
    auto db = openOk();
    ASSERT_TRUE(isOk(get(db->add(newSticker(1)))));
    ASSERT_TRUE(isOk(get(db->setTags(1, {"b;A;a; ;c", std::string(40, 'z'), "\x01x"}))));
    EXPECT_EQ(rowOf(*db, 1).tags,
              (std::vector<std::string>{"A", "b", "c", "x", std::string(32, 'z')}));
    std::vector<std::string> many;
    many.reserve(33);
    for (int i = 0; i < 33; ++i) {
        many.push_back("t" + std::to_string(i));
    }
    EXPECT_EQ(get(db->setTags(1, many)).error().code, ErrorCode::UsageInvalidArgument);
    many.pop_back();
    EXPECT_TRUE(isOk(get(db->setTags(1, many))));
    EXPECT_EQ(get(db->setTags(2, {"x"})).error().code, ErrorCode::StickerUnknownDevice);
}

TEST_F(DatabaseTest, ListSearchesNameSerialAndTag) {
    auto db = openOk();
    ASSERT_TRUE(isOk(get(db->add(newSticker(123, "Kitchen", {"floor1"})))));
    ASSERT_TRUE(isOk(get(db->add(newSticker(456, "Garage", {"Outside"})))));
    ASSERT_TRUE(isOk(get(db->add(newSticker(789, "100%_done")))));
    EXPECT_EQ(get(db->list(textQuery("kitch")))->size(), 1U);
    EXPECT_EQ(get(db->list(textQuery("45")))->front().serial, 456U);
    EXPECT_EQ(get(db->list(textQuery("outs")))->front().serial, 456U);
    EXPECT_EQ(get(db->list(textQuery("%_")))->front().serial, 789U);
    EXPECT_EQ(get(db->list(tagQuery("OUTSIDE")))->size(), 1U);
    EXPECT_EQ(get(db->list())->size(), 3U);
}

TEST_F(DatabaseTest, DatabaseIsBoundedTo100000Stickers) {
    {
        ASSERT_TRUE(openOk());
    }
    {
        RawConnection raw(file());
        ASSERT_TRUE(raw.exec(QStringLiteral(
            "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 100000) "
            "INSERT INTO sticker (serial) SELECT i FROM n")));
    }
    auto db = openOk();
    EXPECT_EQ(get(db->info())->stickers, maxStickers);
    EXPECT_EQ(get(db->list())->size(), maxStickers);
    auto full = get(db->add(newSticker(200000)));
    ASSERT_FALSE(full);
    EXPECT_EQ(full.error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_EQ(get(db->recordRead(200001, basic(200001), {})).error().code,
              ErrorCode::UsageInvalidArgument);
    // An existing row is still updated.
    EXPECT_TRUE(isOk(get(db->recordRead(5, basic(5), {}))));
}

TEST_F(DatabaseTest, RecordReadCreatesRowAndSetsFacts) {
    auto db = openOk();
    ASSERT_TRUE(isOk(get(db->recordRead(42, basic(42, 3), {}))));
    auto row = rowOf(*db, 42);
    EXPECT_EQ(row.firmware, "2.0.3");
    EXPECT_EQ(row.configVersion, 2U);
    ASSERT_TRUE(row.firstSeen && row.lastSeen);
    const TimePoint first = row.firstSeen.value_or(TimePoint{});
    EXPECT_EQ(row.keyState, KeyState::NoKey);
    advance(milliseconds(5000));
    ASSERT_TRUE(isOk(get(db->recordRead(42, basic(42, 3), {}))));
    row = rowOf(*db, 42);
    EXPECT_EQ(row.firstSeen, first);
    EXPECT_EQ(row.lastSeen.value_or(TimePoint{}) - first, milliseconds(5000));
    ASSERT_TRUE(isOk(get(db->recordResult(42, "written", {}))));
    EXPECT_EQ(rowOf(*db, 42).lastResult, "written");
    EXPECT_EQ(get(db->recordResult(42, "Bad Id", {})).error().code,
              ErrorCode::UsageInvalidArgument);
    // D23: a result of an unknown STICKER saves it (without a key).
    ASSERT_TRUE(isOk(get(db->recordResult(43, "sticker.unknown_device", {}))));
    EXPECT_TRUE(get(db->find(43))->has_value());
}

TEST_F(DatabaseTest, ChangeLogBaseThenDiffsAndNothingForUnchangedReads) {
    auto db = openOk();
    const auto config = configWith({{"lrw_region", "EU868"}, {"interval_report", "900"}});
    ASSERT_TRUE(isOk(get(db->recordRead(1, basic(1), config))));
    ASSERT_TRUE(isOk(get(db->recordRead(1, basic(1), config)))); // unchanged: no entry
    auto log = get(db->changeLog(1)).value();
    ASSERT_EQ(log.size(), 1U);
    EXPECT_TRUE(log[0].base);
    EXPECT_EQ(log[0].kind, "read");
    EXPECT_EQ(log[0].firmware, "2.0.0");
    EXPECT_NE(log[0].changesJson.find("\"lorawan.lrw_region\":\"EU868\""), std::string::npos);
    EXPECT_NE(log[0].changesJson.find("interval_report"), std::string::npos);

    ASSERT_TRUE(isOk(get(db->recordRead(1, basic(1), configWith({{"interval_report", "600"}})))));
    log = get(db->changeLog(1)).value();
    ASSERT_EQ(log.size(), 2U);
    EXPECT_FALSE(log[1].base);
    EXPECT_EQ(log[1].changesJson, "{\"application.interval_report\":\"600\"}");

    // A firmware change alone is an identity entry.
    ASSERT_TRUE(isOk(get(db->recordRead(1, basic(1, 1), {}))));
    log = get(db->changeLog(1)).value();
    ASSERT_EQ(log.size(), 3U);
    EXPECT_EQ(log[2].changesJson, "{}");
    EXPECT_EQ(log[2].firmware, "2.0.1");

    // A batch write is logged as "write".
    ASSERT_TRUE(isOk(get(db->recordResult(1, "written", configWith({{"lrw_region", "US915"}})))));
    log = get(db->changeLog(1)).value();
    ASSERT_EQ(log.size(), 4U);
    EXPECT_EQ(log[3].kind, "write");
    EXPECT_EQ(log[3].changesJson, "{\"lorawan.lrw_region\":\"US915\"}");
}

TEST_F(DatabaseTest, ChangeLogNeverHoldsSecretSettings) {
    auto db = openOk();
    sticker::proto::ConfigValues config = configWith({{"lrw_region", "EU868"}});
    std::size_t secrets = 0;
    for (const sticker::Setting& setting : sticker::settings()) {
        if (setting.secret && setting.group) {
            config.set(*setting.group, setting.field,
                       sticker::proto::Bytes(setting.size, std::byte{0xAB}));
            ++secrets;
        }
    }
    ASSERT_EQ(secrets, 4U);
    ASSERT_TRUE(isOk(get(db->recordRead(1, basic(1), config))));
    ASSERT_TRUE(isOk(get(db->recordResult(1, "written", config))));
    for (const LogEntry& entry : get(db->changeLog(1)).value()) {
        EXPECT_EQ(entry.changesJson.find("abab"), std::string::npos) << entry.changesJson;
        EXPECT_EQ(entry.changesJson.find("ABAB"), std::string::npos) << entry.changesJson;
        for (const sticker::Setting& setting : sticker::settings()) {
            if (setting.secret || !setting.onWire) {
                EXPECT_EQ(entry.changesJson.find(std::string(setting.name)), std::string::npos)
                    << setting.name;
            }
        }
    }
    RawConnection raw(file());
    EXPECT_FALSE(
        raw.value(QStringLiteral("SELECT 1 FROM log WHERE changes_json LIKE '%abab%'")).isValid());
}

TEST_F(DatabaseTest, ChangeLogKeepsAtMost200EntriesAndRebases) {
    auto db = openOk();
    for (int i = 0; i < 205; ++i) {
        const std::string interval = std::to_string(60 + i);
        ASSERT_TRUE(isOk(get(db->recordRead(
            1, basic(1),
            configWith({{"lrw_region", "EU868"}, {"interval_report", interval.c_str()}})))));
    }
    const auto log = get(db->changeLog(1)).value();
    ASSERT_EQ(log.size(), maxLogEntriesPerSticker);
    EXPECT_TRUE(log.front().base);
    // The new base carries the whole configuration as of its time.
    EXPECT_NE(log.front().changesJson.find("lrw_region"), std::string::npos);
    EXPECT_NE(log.front().changesJson.find("\"65\""), std::string::npos);
    EXPECT_EQ(log.back().changesJson, "{\"application.interval_report\":\"264\"}");
}

TEST_F(DatabaseTest, RetentionPrunesOldEntriesAndOffKeepsThem) {
    auto db = open(Keychain::Fake, {}, StickerDatabase::defaultBusyTimeout, Retention::Days30);
    ASSERT_TRUE(db);
    ASSERT_TRUE(isOk(get((*db)->recordRead(1, basic(1), configWith({{"interval_report", "60"}})))));
    advance(std::chrono::days(20));
    ASSERT_TRUE(
        isOk(get((*db)->recordRead(1, basic(1), configWith({{"interval_report", "120"}})))));
    advance(std::chrono::days(20)); // the first entry is now 40 days old
    ASSERT_TRUE(isOk(get((*db)->recordRead(1, basic(1), configWith({{"lrw_region", "US915"}})))));
    auto log = get((*db)->changeLog(1)).value();
    ASSERT_EQ(log.size(), 2U);
    EXPECT_TRUE(log[0].base);
    EXPECT_NE(log[0].changesJson.find("\"120\""), std::string::npos);

    // Everything aged out: one base with the configuration stays.
    advance(std::chrono::days(100));
    ASSERT_TRUE(isOk(get((*db)->setRetention(Retention::Days30))));
    log = get((*db)->changeLog(1)).value();
    ASSERT_EQ(log.size(), 1U);
    EXPECT_TRUE(log[0].base);
    EXPECT_NE(log[0].changesJson.find("US915"), std::string::npos);
    EXPECT_NE(log[0].changesJson.find("\"120\""), std::string::npos);

    ASSERT_TRUE(isOk(get((*db)->setRetention(Retention::Off))));
    ASSERT_TRUE(
        isOk(get((*db)->recordRead(1, basic(1), configWith({{"interval_report", "300"}})))));
    advance(std::chrono::days(400));
    ASSERT_TRUE(
        isOk(get((*db)->recordRead(1, basic(1), configWith({{"interval_report", "600"}})))));
    EXPECT_EQ(get((*db)->changeLog(1))->size(), 3U);
}

TEST_F(DatabaseTest, DeleteRemovesTagsAndLog) {
    auto db = openOk();
    ASSERT_TRUE(isOk(get(db->add(newSticker(1, {}, {"x"})))));
    ASSERT_TRUE(isOk(get(db->recordRead(1, basic(1), configWith({{"interval_report", "60"}})))));
    EXPECT_EQ(get(db->remove({1})).value(), 1U);
    RawConnection raw(file());
    EXPECT_EQ(raw.value(QStringLiteral("SELECT COUNT(*) FROM tag")).toInt(), 0);
    EXPECT_EQ(raw.value(QStringLiteral("SELECT COUNT(*) FROM log")).toInt(), 0);
}

TEST_F(DatabaseTest, RequestsAfterCloseAreCancelledNotBroken) {
    auto db = openOk();
    std::vector<std::future<Status>> pending;
    for (std::uint32_t i = 1; i <= 50; ++i) {
        pending.push_back(db->add(newSticker(i)));
    }
    db.reset(); // closes while requests may still be queued
    for (auto& request : pending) {
        const Status status = request.get(); // never a broken promise
        if (!status) {
            EXPECT_EQ(status.error().code, ErrorCode::Cancelled);
        }
    }
}

TEST_F(DatabaseTest, FullQueueIsReported) {
    auto db = open(Keychain::Fake, {}, milliseconds(2000));
    ASSERT_TRUE(db);
    RawConnection raw(file());
    ASSERT_TRUE(raw.exec(QStringLiteral("BEGIN IMMEDIATE"))); // the worker blocks on the first add
    std::vector<std::future<Status>> pending;
    for (std::uint32_t i = 1; i <= StickerDatabase::queueCapacity + 5; ++i) {
        pending.push_back((*db)->add(newSticker(i)));
    }
    bool sawFull = false;
    for (auto& request : pending) {
        if (request.wait_for(milliseconds(0)) == std::future_status::ready) {
            const Status status = request.get();
            sawFull = sawFull || (!status && status.error().code == ErrorCode::InternalQueueFull);
        }
    }
    EXPECT_TRUE(sawFull);
    ASSERT_TRUE(raw.exec(QStringLiteral("ROLLBACK")));
    db->reset();
}

} // namespace
} // namespace hwio::stickerdb::test
