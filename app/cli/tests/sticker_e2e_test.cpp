// End-to-end tests of `hwio nfc …` and `hwio sticker …` (plan 0041 step 11) with the simulated
// PC/SC service and STICKER (ADR-0127: $HWIO_FAKE_NFC_SCENARIO, builds with HWIO_TEST_OVERRIDES
// only) and the scenarios in tests/nfc_scenarios. Human and --json output.

#include "cli_process.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <qcontainerfwd.h>
#include <qnamespace.h>
#include <string>
#include <utility>

namespace {

using hwio::cli::test::CliProcess;
using hwio::cli::test::RunResult;

const QString keys = QStringLiteral(HWIO_NFC_SCENARIOS_DIR "/keys.csv");

QString readText(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

QJsonObject lastEnvelope(const std::string& out) {
    QJsonObject last;
    for (const QByteArray& line : QByteArray::fromStdString(out).split('\n')) {
        if (!line.isEmpty()) {
            last = QJsonDocument::fromJson(line).object();
        }
    }
    return last;
}

QString errorCode(const RunResult& result) {
    return lastEnvelope(result.out)
        .value(QStringLiteral("error"))
        .toObject()
        .value(QStringLiteral("code"))
        .toString();
}

QJsonObject data(const RunResult& result) {
    return lastEnvelope(result.out).value(QStringLiteral("data")).toObject();
}

class FakeNfcCli : public CliProcess {
protected:
    [[nodiscard]] RunResult hwio(const char* scenario, const QStringList& args,
                                 const QByteArray& input = {}) const {
        return run(args, scenarioEnvironment(scenario), input);
    }

    // Test builds only (ADR-0468): the keys come from a key CSV instead of the database.
    [[nodiscard]] RunResult withKeys(const char* scenario, const QStringList& args,
                                     const QString& keyFile = keys) const {
        QProcessEnvironment env = scenarioEnvironment(scenario);
        env.insert(QStringLiteral("HWIO_STICKER_TEST_KEYS"), keyFile);
        return run(args, env);
    }

    // The private database of the children (cli_process.h; key file `master.key`: the fake
    // keychain of the test builds reports no keychain).
    [[nodiscard]] hwio::Result<std::unique_ptr<hwio::stickerdb::StickerDatabase>>
    openDatabase() const {
        hwio::stickerdb::StickerDatabase::Options options;
        options.directory =
            std::filesystem::path((home() + QStringLiteral("/stickerdb")).toStdU16String());
        return hwio::stickerdb::StickerDatabase::open(std::move(options));
    }

    [[nodiscard]] QProcessEnvironment scenarioEnvironment(const char* scenario) const {
        QProcessEnvironment env = environment();
        env.insert(QStringLiteral("HWIO_FAKE_NFC_SCENARIO"),
                   QStringLiteral(HWIO_NFC_SCENARIOS_DIR "/") + QString::fromLatin1(scenario));
        return env;
    }
};

TEST_F(FakeNfcCli, ReadersHumanAndJson) {
    const RunResult human =
        hwio("sticker.json", {QStringLiteral("nfc"), QStringLiteral("readers")});
    ASSERT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("tag present"), std::string::npos);
    EXPECT_NE(human.out.find("ACR1552 1S CL Reader PICC"), std::string::npos);
    const RunResult json = hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("nfc"),
                                                 QStringLiteral("readers")});
    ASSERT_EQ(json.exitCode, 0) << json.err;
    const QJsonArray readers = data(json).value(QStringLiteral("readers")).toArray();
    ASSERT_EQ(readers.size(), 2);
    EXPECT_TRUE(readers.at(0).toObject().value(QStringLiteral("tagPresent")).toBool());
    EXPECT_EQ(readers.at(0).toObject().value(QStringLiteral("quirks")).toString(),
              QStringLiteral("standard"));
}

TEST_F(FakeNfcCli, NoServiceIsADependencyError) {
    const RunResult result =
        hwio("no_service.json",
             {QStringLiteral("--json"), QStringLiteral("nfc"), QStringLiteral("readers")});
    EXPECT_NE(result.exitCode, 0);
    EXPECT_EQ(errorCode(result), QStringLiteral("dependency.pcsc_not_found"));
}

TEST_F(FakeNfcCli, BasicInfoNeedsNoKey) {
    const RunResult result =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("basic-info")});
    ASSERT_EQ(result.exitCode, 0) << result.err << result.out;
    EXPECT_EQ(data(result).value(QStringLiteral("serial")).toInteger(), 2162190413);
    EXPECT_EQ(data(result).value(QStringLiteral("firmware")).toString(), QStringLiteral("2.0.0"));
}

TEST_F(FakeNfcCli, InfoWithTheKeyFile) {
    const RunResult human =
        withKeys("sticker.json", {QStringLiteral("sticker"), QStringLiteral("info")});
    ASSERT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("2162190413  (Front door)"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("claim-active"), std::string::npos);
    const RunResult json =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("info")});
    ASSERT_EQ(json.exitCode, 0) << json.err;
    EXPECT_EQ(data(json).value(QStringLiteral("batteryMv")).toInt(), 3012);
    // Keys never appear in the output.
    EXPECT_EQ(json.out.find("000102030405060708090a0b0c0d0e0f"), std::string::npos);
}

TEST_F(FakeNfcCli, EncryptedCommandsNeedASavedKey) {
    const RunResult result =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("info")});
    EXPECT_NE(result.exitCode, 0);
    EXPECT_EQ(errorCode(result), QStringLiteral("sticker.unknown_device")) << result.out;
    // D23: the STICKER read without a key is saved without one.
    const auto db = openDatabase();
    ASSERT_TRUE(db);
    auto found = (*db)->find(2162190413).get();
    ASSERT_TRUE(found);
    const hwio::stickerdb::StickerSummary row =
        std::move(*found).value_or(hwio::stickerdb::StickerSummary{});
    EXPECT_EQ(row.serial, 2162190413U);
    EXPECT_EQ(row.firmware, "2.0.0");
    EXPECT_EQ(row.keyState, hwio::stickerdb::KeyState::NoKey);
}

// ADR-0468: release builds have no key-file option; the keys come from the database.
TEST_F(FakeNfcCli, TheKeyFileOptionsAreGone) {
    const RunResult info =
        hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                              QStringLiteral("info"), QStringLiteral("--keys"), keys});
    EXPECT_EQ(info.exitCode, 2) << info.out;
    const RunResult mcp =
        hwio("sticker.json", {QStringLiteral("mcp"), QStringLiteral("--sticker-keys"), keys});
    EXPECT_EQ(mcp.exitCode, 2) << mcp.out;
    // $HWIO_STICKER_KEYS is not read any more; the run says how to import the file.
    QProcessEnvironment env = scenarioEnvironment("sticker.json");
    env.insert(QStringLiteral("HWIO_STICKER_KEYS"), keys);
    const RunResult old =
        run({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("info")}, env);
    EXPECT_EQ(errorCode(old), QStringLiteral("sticker.unknown_device")) << old.out;
    EXPECT_NE(old.err.find("$HWIO_STICKER_KEYS is no longer used"), std::string::npos) << old.err;
}

TEST_F(FakeNfcCli, ImportedKeysAreUsedAndNeverPrinted) {
    const RunResult refused =
        hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                              QStringLiteral("db"), QStringLiteral("import"), keys});
    EXPECT_EQ(errorCode(refused), QStringLiteral("usage.confirmation_required")) << refused.out;
    const RunResult imported = hwio(
        "sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("db"),
                         QStringLiteral("import"), keys, QStringLiteral("--yes")});
    ASSERT_EQ(imported.exitCode, 0) << imported.err << imported.out;
    EXPECT_EQ(data(imported).value(QStringLiteral("added")).toInt(), 1);
    EXPECT_EQ(imported.out.find("000102030405060708090a0b0c0d0e0f"), std::string::npos);
    EXPECT_EQ(imported.out.find("101112131415161718191a1b1c1d1e1f"), std::string::npos);
    const RunResult info =
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("info")});
    ASSERT_EQ(info.exitCode, 0) << info.err << info.out;
    EXPECT_NE(info.out.find("2162190413  (Front door)"), std::string::npos) << info.out;
    EXPECT_EQ(info.out.find("000102030405060708090a0b0c0d0e0f"), std::string::npos);

    // Other keys for a saved STICKER: refused without --keys; --keys keep keeps the saved one.
    QTemporaryDir dir;
    const QString other = dir.filePath(QStringLiteral("other.csv"));
    QFile file(other);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("serial,name,secret_key\n2162190413,Front door,abcdef0123456789abcdef0123456789\n");
    file.close();
    const RunResult conflict = hwio(
        "sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("db"),
                         QStringLiteral("import"), other, QStringLiteral("--yes")});
    EXPECT_EQ(errorCode(conflict), QStringLiteral("usage.invalid_argument")) << conflict.out;
    const RunResult kept = hwio(
        "sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("db"),
                         QStringLiteral("import"), other, QStringLiteral("--keys"),
                         QStringLiteral("keep"), QStringLiteral("--yes")});
    ASSERT_EQ(kept.exitCode, 0) << kept.err << kept.out;
    EXPECT_EQ(kept.out.find("abcdef0123456789abcdef0123456789"), std::string::npos);
    const RunResult still =
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("info")});
    EXPECT_EQ(still.exitCode, 0) << still.err << still.out;
}

TEST_F(FakeNfcCli, SetKeySavesTheNewKeyInTheDatabaseFirst) {
    ASSERT_EQ(hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("db"),
                                    QStringLiteral("import"), keys, QStringLiteral("--yes")})
                  .exitCode,
              0);
    const RunResult result =
        hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                              QStringLiteral("set-key"), QStringLiteral("--yes")});
    ASSERT_EQ(result.exitCode, 0) << result.err << result.out;
    EXPECT_TRUE(data(result).value(QStringLiteral("confirmed")).toBool());
    const auto db = openDatabase();
    ASSERT_TRUE(db);
    auto found = (*db)->findKeys(2162190413).get();
    ASSERT_TRUE(found);
    const hwio::sticker::DeviceKeys saved = std::move(*found).value_or(hwio::sticker::DeviceKeys{});
    const auto hex = [](const std::optional<hwio::crypto::SecretKey>& key) {
        return key ? key->toHexForStorage() : std::string();
    };
    const std::string newKey = hex(saved.secretKey);
    EXPECT_EQ(newKey.size(), 32U);
    EXPECT_NE(newKey, "000102030405060708090a0b0c0d0e0f"); // replaced
    EXPECT_FALSE(saved.previousSecretKey);                 // committed
    EXPECT_EQ(hex(saved.vendorKey), "101112131415161718191a1b1c1d1e1f");
    EXPECT_EQ(result.out.find(newKey), std::string::npos); // never printed
}

// D22: a key file still set in Monitor's settings is imported once into the empty database.
#ifdef __linux__ // elsewhere QSettings does not take the test's XDG_CONFIG_HOME
TEST_F(FakeNfcCli, AConfiguredKeyFileIsImportedOnce) {
    ASSERT_TRUE(QDir().mkpath(home() + QStringLiteral("/config/HARDWARIO")));
    const QString ini = home() + QStringLiteral("/config/HARDWARIO/Monitor.ini");
    {
        QFile file(ini);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(("[meta]\nschemaVersion=3\n[sticker]\nkeysFile=" + keys + "\n").toUtf8());
    }
    const RunResult first =
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("info")});
    ASSERT_EQ(first.exitCode, 0) << first.err << first.out;
    EXPECT_NE(first.err.find("was imported into Monitor's database of saved STICKERs. STICKERs "
                             "imported: 1. The file was not changed."),
              std::string::npos)
        << first.err;
    EXPECT_FALSE(readText(ini).contains(QStringLiteral("keysFile")));
    const RunResult second =
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("info")});
    ASSERT_EQ(second.exitCode, 0) << second.err;
    EXPECT_EQ(second.err.find("imported"), std::string::npos) << second.err;
}

TEST_F(FakeNfcCli, AConfiguredKeyFileIsNotImportedIntoADatabaseInUse) {
    // A first read saves the STICKER (without a key): the database is not empty any more.
    (void)hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("basic-info")});
    ASSERT_TRUE(QDir().mkpath(home() + QStringLiteral("/config/HARDWARIO")));
    const QString ini = home() + QStringLiteral("/config/HARDWARIO/Monitor.ini");
    {
        QFile file(ini);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(("[meta]\nschemaVersion=3\n[sticker]\nkeysFile=" + keys + "\n").toUtf8());
    }
    const RunResult run1 =
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("basic-info")});
    EXPECT_NE(run1.err.find("was not imported: the database of saved STICKERs is not empty"),
              std::string::npos)
        << run1.err;
    EXPECT_FALSE(readText(ini).contains(QStringLiteral("keysFile"))); // said once
}
#endif

TEST_F(FakeNfcCli, ErrorsOfTheScenarios) {
    const auto code = [this](const char* scenario) {
        return errorCode(withKeys(scenario, {QStringLiteral("--json"), QStringLiteral("sticker"),
                                             QStringLiteral("info"), QStringLiteral("--wait"),
                                             QStringLiteral("1")}));
    };
    EXPECT_EQ(code("wrong_key.json"), QStringLiteral("sticker.rejected"));
    EXPECT_EQ(code("legacy.json"), QStringLiteral("sticker.legacy_firmware"));
    EXPECT_EQ(code("no_power.json"), QStringLiteral("sticker.no_power"));
    EXPECT_EQ(code("no_tag.json"), QStringLiteral("nfc.no_tag"));
    EXPECT_EQ(code("no_reader.json"), QStringLiteral("nfc.no_reader"));
    EXPECT_EQ(code("tag_lost.json"), QStringLiteral("nfc.tag_lost"));
    EXPECT_EQ(code("unsupported_reader.json"), QStringLiteral("nfc.reader_unsupported"));
}

TEST_F(FakeNfcCli, ConfigGetAndSet) {
    const RunResult get =
        withKeys("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                                  QStringLiteral("config"), QStringLiteral("get")});
    ASSERT_EQ(get.exitCode, 0) << get.err;
    EXPECT_EQ(data(get)
                  .value(QStringLiteral("application"))
                  .toObject()
                  .value(QStringLiteral("interval_report"))
                  .toString(),
              QStringLiteral("900"));
    // --save without --yes in a non-interactive run is refused before anything is sent.
    const RunResult refused =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
                  QStringLiteral("set"), QStringLiteral("application.interval_report=600"),
                  QStringLiteral("--save")});
    EXPECT_EQ(errorCode(refused), QStringLiteral("usage.confirmation_required"));
    const RunResult set = withKeys(
        "reboot.json", {QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("set"),
                        QStringLiteral("application.interval_report=600"), QStringLiteral("--save"),
                        QStringLiteral("--yes")});
    ASSERT_EQ(set.exitCode, 0) << set.err;
    EXPECT_NE(set.out.find("Changed 1 setting. Saved."), std::string::npos) << set.out;
    EXPECT_NE(set.out.find("restarted and answers again"), std::string::npos) << set.out;
    const RunResult bad =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
                  QStringLiteral("set"), QStringLiteral("application.interval_report=5")});
    EXPECT_EQ(errorCode(bad), QStringLiteral("usage.invalid_argument"));
}

TEST_F(FakeNfcCli, SetKeyWritesTheKeyFileFirst) {
    QTemporaryDir dir;
    const QString copy = dir.filePath(QStringLiteral("keys.csv"));
    ASSERT_TRUE(QFile::copy(keys, copy));
    QFile::setPermissions(copy, QFile::ReadOwner | QFile::WriteOwner);
    const RunResult result = withKeys("sticker.json",
                                      {QStringLiteral("--json"), QStringLiteral("sticker"),
                                       QStringLiteral("set-key"), QStringLiteral("--yes")},
                                      copy);
    ASSERT_EQ(result.exitCode, 0) << result.err << result.out;
    EXPECT_TRUE(data(result).value(QStringLiteral("confirmed")).toBool());
    QFile file(copy);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(file.readAll());
    EXPECT_FALSE(
        text.contains(QStringLiteral("000102030405060708090a0b0c0d0e0f"))); // old key replaced
    EXPECT_TRUE(
        text.contains(QStringLiteral("101112131415161718191a1b1c1d1e1f"))); // vendor key kept
    EXPECT_TRUE(QFile::exists(copy + QStringLiteral(".bak")));
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    ASSERT_GE(lines.size(), 2);
    const QString newKey = lines.at(1).split(QLatin1Char(',')).value(2);
    EXPECT_EQ(newKey.size(), 32);
    EXPECT_EQ(result.out.find(newKey.toStdString()), std::string::npos); // never printed
}

TEST_F(FakeNfcCli, DestructiveCommandsNeedYes) {
    const RunResult result =
        withKeys("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                                  QStringLiteral("command"), QStringLiteral("factory-reset")});
    EXPECT_EQ(errorCode(result), QStringLiteral("usage.confirmation_required"));
    const RunResult sample =
        withKeys("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                                  QStringLiteral("command"), QStringLiteral("sample")});
    ASSERT_EQ(sample.exitCode, 0) << sample.err;
    EXPECT_EQ(data(sample).value(QStringLiteral("temperature")).toInt(), 2215);
}

TEST_F(FakeNfcCli, HistoryAndW1) {
    const RunResult history =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("history")});
    ASSERT_EQ(history.exitCode, 0) << history.err;
    EXPECT_EQ(data(history).value(QStringLiteral("pages")).toArray().size(), 3);
    const RunResult w1 =
        withKeys("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                                  QStringLiteral("w1"), QStringLiteral("scan")});
    ASSERT_EQ(w1.exitCode, 0) << w1.err;
    EXPECT_EQ(data(w1).value(QStringLiteral("roms")).toArray().at(0).toString(),
              QStringLiteral("28ff641e8516036c"));
}

TEST_F(FakeNfcCli, ConsoleSendsFramesAndRefusesLocks) {
    const RunResult result =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("nfc"), QStringLiteral("console")},
             QByteArray("02 AD 02 02\n02 22 00 00\n"));
    ASSERT_EQ(result.exitCode, 0) << result.err;
    EXPECT_NE(result.out.find("\"response\":\"00 0C\""), std::string::npos) << result.out;
    EXPECT_NE(result.err.find("Refused: 0x22"), std::string::npos) << result.err;
}

TEST_F(FakeNfcCli, ConfigExportAndImportFiles) {
    QTemporaryDir dir;
    const QString json = dir.filePath(QStringLiteral("config.json"));
    const RunResult out =
        withKeys("sticker.json", {QStringLiteral("sticker"), QStringLiteral("config"),
                                  QStringLiteral("get"), QStringLiteral("--out"), json});
    ASSERT_EQ(out.exitCode, 0) << out.err;
    QFile file(json);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray exported = file.readAll();
    EXPECT_TRUE(exported.contains("com.hardwario.sticker.config-export"));
    // ADR-0470: `config get --out` writes the LoRaWAN keys (base64), so the file can be applied
    // again; standard output says only where.
    EXPECT_TRUE(
        exported.contains(QByteArray::fromHex("2b7e151628aed2a6abf7158809cf4f3c").toBase64()));
    EXPECT_EQ(out.out.find("2b7e151628aed2a6"), std::string::npos) << out.out;
    const RunResult in = withKeys(
        "sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                         QStringLiteral("config"), QStringLiteral("set"), QStringLiteral("--from"),
                         json, QStringLiteral("application.interval_report=1200")});
    ASSERT_EQ(in.exitCode, 0) << in.err << in.out;
    EXPECT_GT(data(in).value(QStringLiteral("changed")).toInt(), 5);
}

TEST_F(FakeNfcCli, TemplatesAndBatch) {
    QTemporaryDir dir;
    const QString folder = dir.filePath(QStringLiteral("templates"));
    const RunResult save =
        withKeys("sticker.json",
                 {QStringLiteral("sticker"), QStringLiteral("template"), QStringLiteral("save"),
                  QStringLiteral("field"), QStringLiteral("--dir"), folder});
    ASSERT_EQ(save.exitCode, 0) << save.err;
    const RunResult list =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("template"),
              QStringLiteral("list"), QStringLiteral("--dir"), folder});
    ASSERT_EQ(list.exitCode, 0) << list.err;
    EXPECT_EQ(data(list).value(QStringLiteral("templates")).toArray().at(0).toString(),
              QStringLiteral("field"));
    const RunResult apply =
        withKeys("sticker.json",
                 {QStringLiteral("sticker"), QStringLiteral("template"), QStringLiteral("apply"),
                  QStringLiteral("field"), QStringLiteral("--dir"), folder});
    ASSERT_EQ(apply.exitCode, 0) << apply.err;
    const QString batchFile = dir.filePath(QStringLiteral("batch.csv"));
    const RunResult batch = withKeys(
        "sticker.json", {QStringLiteral("sticker"), QStringLiteral("batch"), QStringLiteral("scan"),
                         QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--format"),
                         QStringLiteral("csv"), QStringLiteral("--out"), batchFile});
    ASSERT_EQ(batch.exitCode, 0) << batch.err;
    EXPECT_TRUE(QFile::exists(batchFile));
}

// ---- plan 0068 A4: hwio sticker batch change (ADR-0465, ADR-0468) ------------------------------

TEST_F(FakeNfcCli, BatchChangeWritesOnlyTheDifferencesAndReportsEachSticker) {
    QTemporaryDir dir;
    const QString report = dir.filePath(QStringLiteral("report.csv"));
    const RunResult changed = withKeys(
        "sticker.json",
        {QStringLiteral("sticker"), QStringLiteral("batch"), QStringLiteral("change"),
         QStringLiteral("application.interval_report=600"),
         QStringLiteral("application.interval_sample=60"), QStringLiteral("--count"),
         QStringLiteral("1"), QStringLiteral("--report"), report, QStringLiteral("--yes")});
    ASSERT_EQ(changed.exitCode, 0) << changed.err << changed.out;
    EXPECT_NE(changed.out.find("2162190413  (Front door)  changed: application.interval_report; "
                               "the STICKER restarts"),
              std::string::npos)
        << changed.out;
    EXPECT_NE(changed.out.find("Changed 1 · Already set 0 · Failed 0"), std::string::npos)
        << changed.out;
    const QString csv = readText(report);
    EXPECT_TRUE(
        csv.startsWith(QStringLiteral("serial,name,result,changed_settings,error,time\r\n")))
        << csv.toStdString();
    EXPECT_TRUE(
        csv.contains(QStringLiteral("2162190413,Front door,written,application.interval_report,,")))
        << csv.toStdString();
    EXPECT_FALSE(csv.contains(QStringLiteral("000102030405060708090a0b0c0d0e0f")));

    // The fake's own value: already set, nothing written (each run is a new fake STICKER).
    const RunResult json =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
                  QStringLiteral("change"), QStringLiteral("application.interval_report=900"),
                  QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--yes")});
    ASSERT_EQ(json.exitCode, 0) << json.err << json.out;
    const QList<QByteArray> lines = QByteArray::fromStdString(json.out).trimmed().split('\n');
    ASSERT_EQ(lines.size(), 2) << json.out;
    const QJsonObject event =
        QJsonDocument::fromJson(lines.front()).object().value(QStringLiteral("data")).toObject();
    EXPECT_EQ(event.value(QStringLiteral("result")).toString(), QStringLiteral("unchanged"));
    EXPECT_EQ(event.value(QStringLiteral("serial")).toInteger(), 2162190413);
    EXPECT_EQ(data(json).value(QStringLiteral("unchanged")).toInt(), 1);
    EXPECT_EQ(json.out.find("000102030405060708090a0b0c0d0e0f"), std::string::npos);
    EXPECT_EQ(json.out.find("101112131415161718191a1b1c1d1e1f"), std::string::npos);
}

TEST_F(FakeNfcCli, BatchChangeFromATemplateOfTheStickerChangesNothing) {
    QTemporaryDir dir;
    const QString folder = dir.filePath(QStringLiteral("templates"));
    const RunResult save =
        withKeys("sticker.json",
                 {QStringLiteral("sticker"), QStringLiteral("template"), QStringLiteral("save"),
                  QStringLiteral("field"), QStringLiteral("--dir"), folder});
    ASSERT_EQ(save.exitCode, 0) << save.err;
    const RunResult batch =
        withKeys("sticker.json",
                 {QStringLiteral("sticker"), QStringLiteral("batch"), QStringLiteral("change"),
                  QStringLiteral("--template"), QStringLiteral("field"), QStringLiteral("--dir"),
                  folder, QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--yes")});
    ASSERT_EQ(batch.exitCode, 0) << batch.err << batch.out;
    EXPECT_NE(batch.out.find("already has these settings"), std::string::npos) << batch.out;
}

TEST_F(FakeNfcCli, BatchChangeFailuresAreRowsAndTheExitCodeIsTheWorstOne) {
    const auto run = [this](const char* scenario) {
        return withKeys(
            scenario, {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
                       QStringLiteral("change"), QStringLiteral("application.interval_report=600"),
                       QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--yes"),
                       QStringLiteral("--wait"), QStringLiteral("2")});
    };
    const RunResult legacy = run("legacy.json");
    EXPECT_EQ(legacy.exitCode, 6) << legacy.out;
    EXPECT_NE(legacy.out.find(R"("result":"failed")"), std::string::npos) << legacy.out;
    EXPECT_EQ(errorCode(legacy), QStringLiteral("sticker.legacy_firmware"));
    EXPECT_EQ(data(legacy).value(QStringLiteral("failed")).toInt(), 1);
    const RunResult wrong = run("wrong_key.json");
    EXPECT_EQ(wrong.exitCode, 6) << wrong.out;
    EXPECT_EQ(errorCode(wrong), QStringLiteral("sticker.rejected"));
    // A reader-level error stops the run.
    EXPECT_EQ(errorCode(run("no_reader.json")), QStringLiteral("nfc.no_reader"));
}

TEST_F(FakeNfcCli, BatchChangeRefusesOneWireSlotsAndAsksFirst) {
    const RunResult w1 =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
                  QStringLiteral("change"), QStringLiteral("sensors.sensor1_rom=28ff641e8516036c"),
                  QStringLiteral("--yes")});
    EXPECT_EQ(w1.exitCode, 2);
    EXPECT_EQ(errorCode(w1), QStringLiteral("usage.invalid_argument"));
    const RunResult nothing =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
                  QStringLiteral("change"), QStringLiteral("--yes")});
    EXPECT_EQ(nothing.exitCode, 2);
    const RunResult unconfirmed =
        withKeys("sticker.json",
                 {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
                  QStringLiteral("change"), QStringLiteral("application.interval_report=600")});
    EXPECT_EQ(unconfirmed.exitCode, 2);
    EXPECT_EQ(errorCode(unconfirmed), QStringLiteral("usage.confirmation_required"));
}

// ---- plan 0041 addition 2026-11-24: field recovery per reader (ADR-0412), hung firmware
// (ADR-0413). The ACR1581 scenario's reader dies on RF off/on and the fake logs
// "fake: RF off/on sent to" - any RF off/on fails these tests.

constexpr const char* rfKillMarker = "fake: RF off/on sent to";

TEST_F(FakeNfcCli, Acr1581IsUntestedAndAsksTheUser) {
    const RunResult json =
        hwio("acr1581_rf_kills.json",
             {QStringLiteral("--json"), QStringLiteral("nfc"), QStringLiteral("readers")});
    ASSERT_EQ(json.exitCode, 0) << json.err;
    const QJsonObject reader =
        data(json).value(QStringLiteral("readers")).toArray().at(0).toObject();
    EXPECT_EQ(reader.value(QStringLiteral("fieldRecovery")).toString(), QStringLiteral("ask-user"));
    EXPECT_FALSE(reader.value(QStringLiteral("verified")).toBool());
    const RunResult human =
        hwio("acr1581_rf_kills.json", {QStringLiteral("nfc"), QStringLiteral("readers")});
    EXPECT_NE(human.out.find("standard (untested)"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("ask-user"), std::string::npos) << human.out;
    // The ACR1552 is the verified RF off/on reader; an unknown reader asks the user (N-2).
    const RunResult acr1552 = hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("nfc"),
                                                    QStringLiteral("readers")});
    EXPECT_EQ(data(acr1552)
                  .value(QStringLiteral("readers"))
                  .toArray()
                  .at(0)
                  .toObject()
                  .value(QStringLiteral("fieldRecovery"))
                  .toString(),
              QStringLiteral("rf-off-on"));
    const RunResult unknown =
        hwio("unsupported_reader.json",
             {QStringLiteral("--json"), QStringLiteral("nfc"), QStringLiteral("readers")});
    EXPECT_EQ(data(unknown)
                  .value(QStringLiteral("readers"))
                  .toArray()
                  .at(0)
                  .toObject()
                  .value(QStringLiteral("fieldRecovery"))
                  .toString(),
              QStringLiteral("ask-user"));
}

TEST_F(FakeNfcCli, Acr1581BasicInfoWithoutRfOffOn) {
    const RunResult result =
        hwio("acr1581_rf_kills.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("basic-info")});
    ASSERT_EQ(result.exitCode, 0) << result.err << result.out;
    EXPECT_EQ(data(result).value(QStringLiteral("serial")).toInteger(), 2162190413);
    EXPECT_EQ(result.err.find(rfKillMarker), std::string::npos) << result.err;
}

TEST_F(FakeNfcCli, Acr1581SaveAsksToLiftTheStickerAndComesBack) {
    const RunResult set =
        withKeys("acr1581_rf_kills.json",
                 {QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("set"),
                  QStringLiteral("application.interval_report=600"), QStringLiteral("--save"),
                  QStringLiteral("--yes")});
    ASSERT_EQ(set.exitCode, 0) << set.err << set.out;
    EXPECT_NE(set.out.find("restarted and answers again"), std::string::npos) << set.out;
    EXPECT_NE(set.err.find("Lift the STICKER and place it back."), std::string::npos) << set.err;
    EXPECT_EQ(set.err.find(rfKillMarker), std::string::npos) << set.err;
}

TEST_F(FakeNfcCli, Acr1581ConsoleCycleAsksTheUser) {
    const RunResult json =
        hwio("acr1581_rf_kills.json",
             {QStringLiteral("--json"), QStringLiteral("nfc"), QStringLiteral("console")},
             QByteArray("cycle\n02 AD 02 02\n"));
    ASSERT_EQ(json.exitCode, 0) << json.err;
    EXPECT_NE(json.out.find("\"fieldRecovery\":\"ask-user\""), std::string::npos) << json.out;
    EXPECT_NE(json.out.find("\"response\":\"00 0C\""), std::string::npos) << json.out;
    EXPECT_NE(json.err.find("Lift the STICKER and place it back."), std::string::npos) << json.err;
    EXPECT_EQ(json.err.find(rfKillMarker), std::string::npos) << json.err;
    const RunResult human =
        hwio("acr1581_rf_kills.json", {QStringLiteral("nfc"), QStringLiteral("console")},
             QByteArray("cycle\n"));
    ASSERT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("< STICKER placed back"), std::string::npos) << human.out;
}

// Control: the marker is seen when RF off/on does reach a reader that dies on it.
TEST_F(FakeNfcCli, RfOffOnOnAKillingReaderIsSeen) {
    QTemporaryDir dir;
    const QString scenario = dir.filePath(QStringLiteral("rf_kills_acr1552.json"));
    QFile file(scenario);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(R"({ "readers": [ { "name": "ACS ACR1552 1S CL Reader PICC 00 00",
                   "rfKillsReader": true, "tag": { "serial": 2162190413 } } ] })");
    file.close();
    QProcessEnvironment env = environment();
    env.insert(QStringLiteral("HWIO_FAKE_NFC_SCENARIO"), scenario);
    const RunResult result =
        run({QStringLiteral("--json"), QStringLiteral("nfc"), QStringLiteral("console")}, env,
            QByteArray("cycle\n"));
    EXPECT_NE(result.err.find(rfKillMarker), std::string::npos) << result.err << result.out;
    EXPECT_NE(result.out.find("\"fieldRecovery\":\"rf-off-on\""), std::string::npos) << result.out;
}

TEST_F(FakeNfcCli, HungFirmware2IsNotAnswering) {
    const RunResult result =
        hwio("firmware_hung.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("basic-info"),
              QStringLiteral("--wait"), QStringLiteral("1")});
    EXPECT_NE(result.exitCode, 0);
    EXPECT_EQ(errorCode(result), QStringLiteral("sticker.firmware_not_answering")) << result.out;
    EXPECT_NE(result.out.find("GPO 0xD8"), std::string::npos) << result.out;
}

#ifndef _WIN32
// Ctrl+C (SIGTERM is handled the same) while the CLI waits for the user to lift the STICKER ends
// the command at once, not after the reboot window.
TEST_F(FakeNfcCli, CtrlCWhileWaitingForTheLiftEndsTheCommand) {
    QTemporaryDir dir;
    const QString scenario = dir.filePath(QStringLiteral("acr1581_nobody.json"));
    QFile file(scenario);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        R"({ "readers": [ { "name": "ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader PICC] 00 00",
                   "rfKillsReader": true, "tag": { "serial": 2162190413, "rebootReads": 5 } } ] })");
    file.close();
    QProcessEnvironment env = environment();
    env.insert(QStringLiteral("HWIO_FAKE_NFC_SCENARIO"), scenario);
    env.insert(QStringLiteral("HWIO_STICKER_TEST_KEYS"), keys);
    QProcess process;
    process.setProcessEnvironment(env);
    process.start(QStringLiteral(HWIO_CLI_EXECUTABLE),
                  {QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("set"),
                   QStringLiteral("application.interval_report=600"), QStringLiteral("--save"),
                   QStringLiteral("--yes")});
    ASSERT_TRUE(process.waitForStarted(10000));
    QByteArray err;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!err.contains("Lift the STICKER and place it back.") &&
           std::chrono::steady_clock::now() < deadline && process.state() != QProcess::NotRunning) {
        process.waitForReadyRead(50);
        err += process.readAllStandardError();
    }
    ASSERT_TRUE(err.contains("Lift the STICKER and place it back.")) << err.toStdString();
    const auto before = std::chrono::steady_clock::now();
    process.terminate();
    ASSERT_TRUE(process.waitForFinished(20000));
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds(10));
    err += process.readAllStandardError();
    // The save itself went through; the cancelled wait is reported, as for any restart wait.
    const QByteArray out = process.readAllStandardOutput();
    EXPECT_TRUE(out.contains("did not answer again yet")) << err.toStdString() << out.toStdString();
    EXPECT_FALSE(err.contains(rfKillMarker)) << err.toStdString();
}
#endif

} // namespace
