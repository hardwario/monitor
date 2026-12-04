// End-to-end tests of `hwio nfc …` and `hwio sticker …` (plan 0041 step 11) with the simulated
// PC/SC service and STICKER (ADR-0127: $HWIO_FAKE_NFC_SCENARIO, builds with HWIO_TEST_OVERRIDES
// only) and the scenarios in tests/nfc_scenarios. Human and --json output.

#include "cli_process.h"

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
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <chrono>
#include <qcontainerfwd.h>
#include <qnamespace.h>
#include <string>

namespace {

using hwio::cli::test::CliProcess;
using hwio::cli::test::RunResult;

const QString keys = QStringLiteral(HWIO_NFC_SCENARIOS_DIR "/keys.csv");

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
        QProcessEnvironment env = environment();
        env.insert(QStringLiteral("HWIO_FAKE_NFC_SCENARIO"),
                   QStringLiteral(HWIO_NFC_SCENARIOS_DIR "/") + QString::fromLatin1(scenario));
        env.remove(QStringLiteral("HWIO_STICKER_KEYS"));
        return run(args, env, input);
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
    const RunResult human = hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("info"),
                                                  QStringLiteral("--keys"), keys});
    ASSERT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("2162190413  (Front door)"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("claim-active"), std::string::npos);
    const RunResult json =
        hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                              QStringLiteral("info"), QStringLiteral("--keys"), keys});
    ASSERT_EQ(json.exitCode, 0) << json.err;
    EXPECT_EQ(data(json).value(QStringLiteral("batteryMv")).toInt(), 3012);
    // Keys never appear in the output.
    EXPECT_EQ(json.out.find("000102030405060708090a0b0c0d0e0f"), std::string::npos);
}

TEST_F(FakeNfcCli, EncryptedCommandsNeedAKeyFile) {
    const RunResult result =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("info")});
    EXPECT_NE(result.exitCode, 0);
    EXPECT_EQ(errorCode(result), QStringLiteral("usage.invalid_argument"));
}

TEST_F(FakeNfcCli, ErrorsOfTheScenarios) {
    const auto code = [this](const char* scenario) {
        return errorCode(hwio(scenario, {QStringLiteral("--json"), QStringLiteral("sticker"),
                                         QStringLiteral("info"), QStringLiteral("--keys"), keys,
                                         QStringLiteral("--wait"), QStringLiteral("1")}));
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
    const RunResult get = hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                                                QStringLiteral("config"), QStringLiteral("get"),
                                                QStringLiteral("--keys"), keys});
    ASSERT_EQ(get.exitCode, 0) << get.err;
    EXPECT_EQ(data(get)
                  .value(QStringLiteral("application"))
                  .toObject()
                  .value(QStringLiteral("interval_report"))
                  .toString(),
              QStringLiteral("900"));
    // --save without --yes in a non-interactive run is refused before anything is sent.
    const RunResult refused =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
              QStringLiteral("set"), QStringLiteral("application.interval_report=600"),
              QStringLiteral("--save"), QStringLiteral("--keys"), keys});
    EXPECT_EQ(errorCode(refused), QStringLiteral("usage.confirmation_required"));
    const RunResult set = hwio(
        "reboot.json", {QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("set"),
                        QStringLiteral("application.interval_report=600"), QStringLiteral("--save"),
                        QStringLiteral("--yes"), QStringLiteral("--keys"), keys});
    ASSERT_EQ(set.exitCode, 0) << set.err;
    EXPECT_NE(set.out.find("Changed 1 setting. Saved."), std::string::npos) << set.out;
    EXPECT_NE(set.out.find("restarted and answers again"), std::string::npos) << set.out;
    const RunResult bad = hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                                                QStringLiteral("config"), QStringLiteral("set"),
                                                QStringLiteral("application.interval_report=5"),
                                                QStringLiteral("--keys"), keys});
    EXPECT_EQ(errorCode(bad), QStringLiteral("usage.invalid_argument"));
}

TEST_F(FakeNfcCli, SetKeyWritesTheKeyFileFirst) {
    QTemporaryDir dir;
    const QString copy = dir.filePath(QStringLiteral("keys.csv"));
    ASSERT_TRUE(QFile::copy(keys, copy));
    QFile::setPermissions(copy, QFile::ReadOwner | QFile::WriteOwner);
    const RunResult result =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("set-key"),
              QStringLiteral("--yes"), QStringLiteral("--keys"), copy});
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
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("command"),
              QStringLiteral("factory-reset"), QStringLiteral("--keys"), keys});
    EXPECT_EQ(errorCode(result), QStringLiteral("usage.confirmation_required"));
    const RunResult sample =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("command"),
              QStringLiteral("sample"), QStringLiteral("--keys"), keys});
    ASSERT_EQ(sample.exitCode, 0) << sample.err;
    EXPECT_EQ(data(sample).value(QStringLiteral("temperature")).toInt(), 2215);
}

TEST_F(FakeNfcCli, HistoryAndW1) {
    const RunResult history =
        hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                              QStringLiteral("history"), QStringLiteral("--keys"), keys});
    ASSERT_EQ(history.exitCode, 0) << history.err;
    EXPECT_EQ(data(history).value(QStringLiteral("pages")).toArray().size(), 3);
    const RunResult w1 = hwio("sticker.json", {QStringLiteral("--json"), QStringLiteral("sticker"),
                                               QStringLiteral("w1"), QStringLiteral("scan"),
                                               QStringLiteral("--keys"), keys});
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
    const RunResult out = hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("config"),
                                                QStringLiteral("get"), QStringLiteral("--out"),
                                                json, QStringLiteral("--keys"), keys});
    ASSERT_EQ(out.exitCode, 0) << out.err;
    QFile file(json);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray exported = file.readAll();
    EXPECT_TRUE(exported.contains("com.hardwario.sticker.config-export"));
    EXPECT_FALSE(exported.contains("2B7E151628AED2A6")); // LoRaWAN keys are never exported
    const RunResult in =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
              QStringLiteral("set"), QStringLiteral("--from"), json,
              QStringLiteral("application.interval_report=1200"), QStringLiteral("--keys"), keys});
    ASSERT_EQ(in.exitCode, 0) << in.err << in.out;
    EXPECT_GT(data(in).value(QStringLiteral("changed")).toInt(), 5);
}

TEST_F(FakeNfcCli, TemplatesAndBatch) {
    QTemporaryDir dir;
    const QString folder = dir.filePath(QStringLiteral("templates"));
    const RunResult save =
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("template"),
                              QStringLiteral("save"), QStringLiteral("field"),
                              QStringLiteral("--dir"), folder, QStringLiteral("--keys"), keys});
    ASSERT_EQ(save.exitCode, 0) << save.err;
    const RunResult list =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("template"),
              QStringLiteral("list"), QStringLiteral("--dir"), folder});
    ASSERT_EQ(list.exitCode, 0) << list.err;
    EXPECT_EQ(data(list).value(QStringLiteral("templates")).toArray().at(0).toString(),
              QStringLiteral("field"));
    const RunResult apply =
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("template"),
                              QStringLiteral("apply"), QStringLiteral("field"),
                              QStringLiteral("--dir"), folder, QStringLiteral("--keys"), keys});
    ASSERT_EQ(apply.exitCode, 0) << apply.err;
    const QString batchFile = dir.filePath(QStringLiteral("batch.csv"));
    const RunResult batch = hwio(
        "sticker.json", {QStringLiteral("sticker"), QStringLiteral("batch"), QStringLiteral("scan"),
                         QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--format"),
                         QStringLiteral("csv"), QStringLiteral("--out"), batchFile,
                         QStringLiteral("--keys"), keys});
    ASSERT_EQ(batch.exitCode, 0) << batch.err;
    EXPECT_TRUE(QFile::exists(batchFile));
}

// ---- plan 0068 A4: hwio sticker batch change (ADR-0465, ADR-0468) ------------------------------

QString readText(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

TEST_F(FakeNfcCli, BatchChangeWritesOnlyTheDifferencesAndReportsEachSticker) {
    QTemporaryDir dir;
    const QString report = dir.filePath(QStringLiteral("report.csv"));
    const RunResult changed =
        hwio("sticker.json",
             {QStringLiteral("sticker"), QStringLiteral("batch"), QStringLiteral("change"),
              QStringLiteral("application.interval_report=600"),
              QStringLiteral("application.interval_sample=60"), QStringLiteral("--count"),
              QStringLiteral("1"), QStringLiteral("--report"), report, QStringLiteral("--yes"),
              QStringLiteral("--keys"), keys});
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
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
              QStringLiteral("change"), QStringLiteral("application.interval_report=900"),
              QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--yes"),
              QStringLiteral("--keys"), keys});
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
        hwio("sticker.json", {QStringLiteral("sticker"), QStringLiteral("template"),
                              QStringLiteral("save"), QStringLiteral("field"),
                              QStringLiteral("--dir"), folder, QStringLiteral("--keys"), keys});
    ASSERT_EQ(save.exitCode, 0) << save.err;
    const RunResult batch =
        hwio("sticker.json",
             {QStringLiteral("sticker"), QStringLiteral("batch"), QStringLiteral("change"),
              QStringLiteral("--template"), QStringLiteral("field"), QStringLiteral("--dir"),
              folder, QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--yes"),
              QStringLiteral("--keys"), keys});
    ASSERT_EQ(batch.exitCode, 0) << batch.err << batch.out;
    EXPECT_NE(batch.out.find("already has these settings"), std::string::npos) << batch.out;
}

TEST_F(FakeNfcCli, BatchChangeFailuresAreRowsAndTheExitCodeIsTheWorstOne) {
    const auto run = [this](const char* scenario) {
        return hwio(scenario,
                    {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
                     QStringLiteral("change"), QStringLiteral("application.interval_report=600"),
                     QStringLiteral("--count"), QStringLiteral("1"), QStringLiteral("--yes"),
                     QStringLiteral("--wait"), QStringLiteral("2"), QStringLiteral("--keys"),
                     keys});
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
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
              QStringLiteral("change"), QStringLiteral("sensors.sensor1_rom=28ff641e8516036c"),
              QStringLiteral("--yes"), QStringLiteral("--keys"), keys});
    EXPECT_EQ(w1.exitCode, 2);
    EXPECT_EQ(errorCode(w1), QStringLiteral("usage.invalid_argument"));
    const RunResult nothing =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
              QStringLiteral("change"), QStringLiteral("--yes"), QStringLiteral("--keys"), keys});
    EXPECT_EQ(nothing.exitCode, 2);
    const RunResult unconfirmed =
        hwio("sticker.json",
             {QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
              QStringLiteral("change"), QStringLiteral("application.interval_report=600"),
              QStringLiteral("--keys"), keys});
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
        hwio("acr1581_rf_kills.json",
             {QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("set"),
              QStringLiteral("application.interval_report=600"), QStringLiteral("--save"),
              QStringLiteral("--yes"), QStringLiteral("--keys"), keys});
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
    env.remove(QStringLiteral("HWIO_STICKER_KEYS"));
    QProcess process;
    process.setProcessEnvironment(env);
    process.start(QStringLiteral(HWIO_CLI_EXECUTABLE),
                  {QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("set"),
                   QStringLiteral("application.interval_report=600"), QStringLiteral("--save"),
                   QStringLiteral("--yes"), QStringLiteral("--keys"), keys});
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
