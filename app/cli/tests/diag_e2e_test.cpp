// End-to-end tests of the M4 diagnostics commands (plan/features/0007, B3; ADR-0070): `hwio
// doctor`, `hwio diag report` and `hwio chester app|lte check` with the fake J-Link library and the
// fake nRF Util. All serial numbers are fake.

#include "cli_process.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QtContainerFwd>
#include <QtSystemDetection>

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <miniz.h>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <csignal>
#endif

namespace {

using hwio::cli::test::CliProcess;
using hwio::cli::test::RunResult;

constexpr const char* oneProbe = R"({"probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"up": [{"name": "Terminal", "size": 1024}, {"name": "Logger", "size": 1024}],
             "down": [{"name": "Terminal", "size": 16}]}}]})";

std::vector<QJsonObject> envelopes(const std::string& out) {
    std::vector<QJsonObject> result;
    for (const QByteArray& line : QByteArray::fromStdString(out).split('\n')) {
        if (!line.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(line);
            EXPECT_TRUE(doc.isObject()) << line.toStdString();
            result.push_back(doc.object());
        }
    }
    return result;
}

QJsonArray checks(const QJsonObject& envelope) {
    return envelope.value(QStringLiteral("data"))
        .toObject()
        .value(QStringLiteral("checks"))
        .toArray();
}

QString statusOf(const QJsonArray& list, const QString& id) {
    for (const auto& value : list) {
        if (value.toObject().value(QStringLiteral("id")).toString() == id) {
            return value.toObject().value(QStringLiteral("status")).toString();
        }
    }
    return {};
}

class DiagCli : public CliProcess {
protected:
    void SetUp() override { useScenario(oneProbe); }

    void useScenario(const char* json) const {
        QFile file(home() + QStringLiteral("/scenario.json"));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(json);
    }

    [[nodiscard]] QProcessEnvironment fakeEnvironment() const {
        QProcessEnvironment env = environment();
        env.insert(QStringLiteral("HWIO_FAKE_JLINK_SCENARIO"),
                   home() + QStringLiteral("/scenario.json"));
        env.insert(QStringLiteral("HWIO_JLINK_LIBRARY"), QStringLiteral(HWIO_FAKE_JLINK_LIBRARY));
        env.insert(QStringLiteral("HWIO_NRFUTIL"), QStringLiteral(HWIO_FAKE_NRFUTIL));
        // M5: the `bluetooth` check on the fake BLE backend (HWIO_TEST_OVERRIDES builds; others
        // read the real adapter, the check is a warning at worst).
        env.insert(QStringLiteral("HWIO_FAKE_BLE_SCENARIO"),
                   QStringLiteral(HWIO_BLE_SCENARIOS_DIR) + QStringLiteral("/") + m_bleScenario);
        // Plan 0041: the NFC checks on the simulated reader.
        env.insert(QStringLiteral("HWIO_FAKE_NFC_SCENARIO"),
                   QStringLiteral(HWIO_NFC_SCENARIOS_DIR "/sticker.json"));
        return env;
    }

    // tests/ble_scenarios/<name> for the `bluetooth` check.
    void useBleScenario(QString name) { m_bleScenario = std::move(name); }

    [[nodiscard]] RunResult hwio(const QStringList& args) const {
        return run(args, fakeEnvironment());
    }

private:
    QString m_bleScenario = QStringLiteral("chester.json");
};

TEST_F(DiagCli, DoctorJson) {
    const RunResult result = hwio({QStringLiteral("--json"), QStringLiteral("doctor")});
    ASSERT_TRUE(result.normalExit);
    EXPECT_EQ(result.exitCode, 0) << result.out << result.err;
    const auto all = envelopes(result.out);
    ASSERT_EQ(all.size(), 1U);
    EXPECT_TRUE(all[0].value(QStringLiteral("ok")).toBool());
    const QJsonArray list = checks(all[0]);
    ASSERT_EQ(list.size(), 14);
    EXPECT_EQ(statusOf(list, QStringLiteral("jlink-software")), QStringLiteral("ok"));
    EXPECT_EQ(statusOf(list, QStringLiteral("nrfutil")), QStringLiteral("ok"));
    EXPECT_EQ(statusOf(list, QStringLiteral("probes")), QStringLiteral("ok"));
    EXPECT_EQ(statusOf(list, QStringLiteral("app-dirs")), QStringLiteral("ok"));
    const QJsonObject first = list.at(0).toObject();
    for (const char* key : {"id", "status", "title", "result", "error"}) {
        EXPECT_TRUE(first.contains(QString::fromLatin1(key))) << key;
    }
    EXPECT_TRUE(first.value(QStringLiteral("error")).isNull());
}

QJsonObject checkOf(const QJsonArray& list, const QString& id) {
    for (const auto& value : list) {
        if (value.toObject().value(QStringLiteral("id")).toString() == id) {
            return value.toObject();
        }
    }
    return {};
}

// Plan 0068 E2: the checks of the database of saved STICKERs (the private test database of
// cli_process.h). `doctor` never creates the database; with one it names the protection of the
// keys and the export reminder, and nothing that identifies a STICKER or its key.
TEST_F(DiagCli, DoctorChecksTheSavedStickersWithoutCreatingThem) {
#ifndef HWIO_TEST_OVERRIDES
    GTEST_SKIP() << "needs HWIO_TEST_OVERRIDES (HWIO_STICKER_TEST_DB)";
#else
    const QString database = home() + QStringLiteral("/stickerdb/stickers.sqlite");
    const RunResult empty = hwio({QStringLiteral("--json"), QStringLiteral("doctor")});
    ASSERT_EQ(empty.exitCode, 0) << empty.out << empty.err;
    const QJsonArray before = checks(envelopes(empty.out).at(0));
    EXPECT_EQ(statusOf(before, QStringLiteral("sticker-database")), QStringLiteral("ok"));
    EXPECT_EQ(checkOf(before, QStringLiteral("sticker-database")).value(QStringLiteral("result")),
              QStringLiteral("Not created yet (no STICKER saved)"));
    EXPECT_EQ(statusOf(before, QStringLiteral("sticker-key-protection")),
              QStringLiteral("skipped"));
    EXPECT_FALSE(QFile::exists(database));

    constexpr const char* secretHex = "000102030405060708090a0b0c0d0e0f";
    const QString keyFile = home() + QStringLiteral("/secret.key");
    {
        QFile file(keyFile);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(secretHex);
    }
    const RunResult added =
        hwio({QStringLiteral("sticker"), QStringLiteral("db"), QStringLiteral("add"),
              QStringLiteral("2162190413"), QStringLiteral("--name"), QStringLiteral("Front door"),
              QStringLiteral("--secret-key-file"), keyFile});
    ASSERT_EQ(added.exitCode, 0) << added.out << added.err;
    ASSERT_TRUE(QFile::exists(database));

    const RunResult saved = hwio({QStringLiteral("--json"), QStringLiteral("doctor")});
    ASSERT_EQ(saved.exitCode, 0) << saved.out << saved.err;
    const QJsonArray after = checks(envelopes(saved.out).at(0));
    EXPECT_EQ(checkOf(after, QStringLiteral("sticker-database")).value(QStringLiteral("result")),
              QStringLiteral("Writable, schema 1. STICKERs saved: 1, with a key: 1"));
    EXPECT_EQ(statusOf(after, QStringLiteral("sticker-key-protection")), QStringLiteral("ok"));
    // The test database keeps its master key in a key file (cli_process.h).
    EXPECT_TRUE(
        checkOf(after, QStringLiteral("sticker-key-protection"))
            .value(QStringLiteral("result"))
            .toString()
            .startsWith(QStringLiteral("Key file in Monitor's data folder — less protected. "
                                       "The keys were never exported")));
    const RunResult human = hwio({QStringLiteral("doctor")});
    for (const std::string& text : {saved.out, saved.err, human.out, human.err}) {
        EXPECT_EQ(text.find("2162190413"), std::string::npos) << text;
        EXPECT_EQ(text.find("Front door"), std::string::npos) << text;
        EXPECT_EQ(text.find(secretHex), std::string::npos) << text;
    }
#endif
}

// M5 (ADR-0088): the bluetooth check; a Bluetooth problem is a warning and keeps exit 0.
TEST_F(DiagCli, DoctorBluetooth) {
#ifndef HWIO_TEST_OVERRIDES
    GTEST_SKIP() << "needs HWIO_TEST_OVERRIDES (HWIO_FAKE_BLE_SCENARIO)";
#endif
    const RunResult ready = hwio({QStringLiteral("--json"), QStringLiteral("doctor")});
    EXPECT_EQ(statusOf(checks(envelopes(ready.out).at(0)), QStringLiteral("bluetooth")),
              QStringLiteral("ok"));
    EXPECT_NE(ready.out.find("Adapter ready (fake0, 00:11:22:33:44:55)"), std::string::npos)
        << ready.out;
    useBleScenario(QStringLiteral("adapter_off.json"));
    const RunResult off = hwio({QStringLiteral("--json"), QStringLiteral("doctor")});
    EXPECT_EQ(off.exitCode, 0) << off.out;
    EXPECT_EQ(statusOf(checks(envelopes(off.out).at(0)), QStringLiteral("bluetooth")),
              QStringLiteral("warning"));
    EXPECT_NE(off.out.find("ble.adapter_off"), std::string::npos) << off.out;
    useBleScenario(QStringLiteral("permission_undetermined.json"));
    const RunResult undecided = hwio({QStringLiteral("doctor")});
    EXPECT_NE(undecided.out.find("Permission will be asked on first use"), std::string::npos)
        << undecided.out;
}

TEST_F(DiagCli, DoctorHuman) {
    const RunResult result = hwio({QStringLiteral("doctor")});
    EXPECT_EQ(result.exitCode, 0) << result.err;
    EXPECT_NE(result.out.find("✓ J-Link Software"), std::string::npos) << result.out;
    EXPECT_NE(result.out.find("✓ J-Link probes"), std::string::npos) << result.out;
    EXPECT_NE(result.out.find("1 found: 801000001"), std::string::npos) << result.out;
    EXPECT_NE(result.out.find("Run `hwio diag report` to create a report for HARDWARIO support."),
              std::string::npos)
        << result.out;
}

TEST_F(DiagCli, DoctorWithoutJLinkExitsWithTheDependencyCode) {
    const RunResult result =
        hwio({QStringLiteral("--jlink-library"), QStringLiteral("/nonexistent/libjlinkarm.so"),
              QStringLiteral("--json"), QStringLiteral("doctor")});
    EXPECT_EQ(result.exitCode, 4) << result.out;
    const auto all = envelopes(result.out);
    ASSERT_EQ(all.size(), 1U);
    EXPECT_FALSE(all[0].value(QStringLiteral("ok")).toBool());
    EXPECT_EQ(all[0].value(QStringLiteral("error")).toObject().value(QStringLiteral("code")),
              QStringLiteral("dependency.jlink_not_found"));
    const QJsonArray list = checks(all[0]); // ADR-0070: the full list also on failure
    ASSERT_EQ(list.size(), 14);
    EXPECT_EQ(statusOf(list, QStringLiteral("probes")), QStringLiteral("skipped"));

    const RunResult human =
        hwio({QStringLiteral("--jlink-library"), QStringLiteral("/nonexistent/libjlinkarm.so"),
              QStringLiteral("doctor")});
    EXPECT_EQ(human.exitCode, 4);
    EXPECT_NE(human.out.find("✗ J-Link Software"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("What to do:"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("1 failed"), std::string::npos) << human.out;
}

// Plan 0078 (D21, ADR-0508): `doctor` lists `jlink-presence` (human and --json), always Ok; it
// counts the SEGGER USB devices of this machine, so the number is not asserted.
TEST_F(DiagCli, DoctorListsJLinkPresence) {
    const QRegularExpression found(
        QStringLiteral("^J-Link Software: found · SEGGER USB devices: \\d+$"));
    const RunResult json = hwio({QStringLiteral("--json"), QStringLiteral("doctor")});
    EXPECT_EQ(json.exitCode, 0) << json.out << json.err;
    const auto all = envelopes(json.out);
    ASSERT_EQ(all.size(), 1U);
    const QJsonArray list = checks(all[0]);
    ASSERT_GE(list.size(), 2);
    EXPECT_EQ(list.at(1).toObject().value(QStringLiteral("id")).toString(),
              QStringLiteral("jlink-presence"));
    const QJsonObject presence = checkOf(list, QStringLiteral("jlink-presence"));
    EXPECT_EQ(presence.value(QStringLiteral("status")).toString(), QStringLiteral("ok"));
    EXPECT_EQ(presence.value(QStringLiteral("title")).toString(),
              QStringLiteral("J-Link detection"));
    const QString result = presence.value(QStringLiteral("result")).toString();
    EXPECT_TRUE(found.match(result).hasMatch()) << result.toStdString();
    EXPECT_TRUE(presence.value(QStringLiteral("error")).isNull());

    const RunResult human = hwio({QStringLiteral("doctor")});
    EXPECT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("✓ J-Link detection"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("J-Link Software: found · SEGGER USB devices: "), std::string::npos)
        << human.out;

    // A set override that does not exist is "not found" (D2); still Ok, not a second failure.
    const RunResult missing =
        hwio({QStringLiteral("--jlink-library"), QStringLiteral("/nonexistent/libjlinkarm.so"),
              QStringLiteral("--json"), QStringLiteral("doctor")});
    const auto failed = envelopes(missing.out);
    ASSERT_EQ(failed.size(), 1U);
    const QJsonObject notFound = checkOf(checks(failed[0]), QStringLiteral("jlink-presence"));
    EXPECT_EQ(notFound.value(QStringLiteral("status")).toString(), QStringLiteral("ok"));
    EXPECT_TRUE(notFound.value(QStringLiteral("result"))
                    .toString()
                    .startsWith(QStringLiteral("J-Link Software: not found · ")))
        << notFound.value(QStringLiteral("result")).toString().toStdString();
}

TEST_F(DiagCli, DoctorWithoutNrfUtilOnlyWarns) {
    const RunResult result =
        hwio({QStringLiteral("--nrfutil"), QStringLiteral("/nonexistent/nrfutil"),
              QStringLiteral("--json"), QStringLiteral("doctor")});
    EXPECT_EQ(result.exitCode, 0) << result.out;
    const auto all = envelopes(result.out);
    ASSERT_EQ(all.size(), 1U);
    EXPECT_EQ(statusOf(checks(all[0]), QStringLiteral("nrfutil")), QStringLiteral("warning"));
}

TEST_F(DiagCli, AppCheckStreamsEveryStep) {
    const RunResult result = hwio({QStringLiteral("--json"), QStringLiteral("chester"),
                                   QStringLiteral("app"), QStringLiteral("check")});
    EXPECT_EQ(result.exitCode, 0) << result.out << result.err;
    const auto all = envelopes(result.out);
    ASSERT_EQ(all.size(), 7U) << result.out;
    const QStringList ids{QStringLiteral("probe"),   QStringLiteral("power"),
                          QStringLiteral("connect"), QStringLiteral("identify"),
                          QStringLiteral("rtt"),     QStringLiteral("rtt-buffers")};
    for (int i = 0; i < 6; ++i) {
        const QJsonObject event =
            all.at(static_cast<std::size_t>(i)).value(QStringLiteral("data")).toObject();
        EXPECT_EQ(event.value(QStringLiteral("type")), QStringLiteral("check"));
        EXPECT_EQ(event.value(QStringLiteral("id")), ids.at(i));
        EXPECT_EQ(event.value(QStringLiteral("status")), QStringLiteral("ok"))
            << ids.at(i).toStdString();
    }
    EXPECT_TRUE(all.back().value(QStringLiteral("ok")).toBool());
    EXPECT_EQ(checks(all.back()).size(), 6);

    const RunResult human =
        hwio({QStringLiteral("chester"), QStringLiteral("app"), QStringLiteral("check")});
    EXPECT_EQ(human.exitCode, 0);
    EXPECT_NE(human.out.find("✓ Connection to the application MCU"), std::string::npos)
        << human.out;
    EXPECT_NE(human.out.find("All checks passed."), std::string::npos) << human.out;
}

TEST_F(DiagCli, AppCheckWithoutPowerExitsWithTheTargetCode) {
    useScenario(R"({"probes": [{"serialNumber": 801000001, "vtref": [[0, 150]]}]})");
    const RunResult result = hwio({QStringLiteral("--json"), QStringLiteral("chester"),
                                   QStringLiteral("app"), QStringLiteral("check")});
    EXPECT_EQ(result.exitCode, 6) << result.out;
    const auto all = envelopes(result.out);
    ASSERT_FALSE(all.empty());
    EXPECT_EQ(all.back().value(QStringLiteral("error")).toObject().value(QStringLiteral("code")),
              QStringLiteral("target.no_power"));
    EXPECT_EQ(statusOf(checks(all.back()), QStringLiteral("connect")), QStringLiteral("skipped"));
}

TEST_F(DiagCli, LteCheckOnTheAppConnectorIsWrongFamily) {
    const RunResult result = hwio({QStringLiteral("--json"), QStringLiteral("chester"),
                                   QStringLiteral("lte"), QStringLiteral("check")});
    EXPECT_EQ(result.exitCode, 6) << result.out;
    const auto all = envelopes(result.out);
    ASSERT_FALSE(all.empty());
    EXPECT_EQ(all.back().value(QStringLiteral("error")).toObject().value(QStringLiteral("code")),
              QStringLiteral("target.wrong_family"));
}

TEST_F(DiagCli, CheckWithoutProbeExitsWithTheProbeCode) {
    useScenario(R"({"probes": []})");
    const RunResult result = hwio({QStringLiteral("--json"), QStringLiteral("chester"),
                                   QStringLiteral("app"), QStringLiteral("check")});
    EXPECT_EQ(result.exitCode, 5) << result.out;
    const auto all = envelopes(result.out);
    ASSERT_FALSE(all.empty());
    EXPECT_EQ(all.back().value(QStringLiteral("error")).toObject().value(QStringLiteral("code")),
              QStringLiteral("probe.not_found"));
}

TEST_F(DiagCli, ReportIsWritten) {
    const QString target = home() + QStringLiteral("/report.zip");
    const RunResult result = hwio({QStringLiteral("--json"), QStringLiteral("diag"),
                                   QStringLiteral("report"), QStringLiteral("-o"), target});
    EXPECT_EQ(result.exitCode, 0) << result.out << result.err;
    const auto all = envelopes(result.out);
    ASSERT_EQ(all.size(), 1U);
    const QJsonObject data = all[0].value(QStringLiteral("data")).toObject();
    EXPECT_TRUE(
        data.value(QStringLiteral("path")).toString().endsWith(QStringLiteral("report.zip")));
    EXPECT_GT(data.value(QStringLiteral("bytes")).toInteger(), 0);
    QFile zip(target);
    ASSERT_TRUE(zip.open(QIODevice::ReadOnly));
    EXPECT_TRUE(zip.read(2) == QByteArray("PK"));

    const RunResult human = hwio({QStringLiteral("diag"), QStringLiteral("report"),
                                  QStringLiteral("-o"), home() + QStringLiteral("/r2.zip")});
    EXPECT_EQ(human.exitCode, 0);
    EXPECT_NE(human.out.find("HARDWARIO Monitor diagnostic report"), std::string::npos)
        << human.out;
}

// ADR-0123 (plan 0015 B2): crash files of the data folder go into crashes/ of the report.
TEST_F(DiagCli, ReportIncludesCrashFiles) {
#ifndef __linux__
    // Elsewhere QStandardPaths takes the system folders, not the test's home.
    GTEST_SKIP() << "the crash folder of the data folder is checked on Linux only";
#endif
    const QString data = home() + QStringLiteral("/data/HARDWARIO/Monitor");
    ASSERT_TRUE(QDir().mkpath(data + QStringLiteral("/crashes")));
    QFile crash(data + QStringLiteral("/crashes/crash-hwio-monitor-20261016-100000.txt"));
    ASSERT_TRUE(crash.open(QIODevice::WriteOnly));
    crash.write("HARDWARIO Monitor crash report\nsignal: 11 (SIGSEGV)\n");
    crash.close();
    const QString target = home() + QStringLiteral("/report.zip");
    const RunResult result =
        hwio({QStringLiteral("diag"), QStringLiteral("report"), QStringLiteral("-o"), target});
    ASSERT_EQ(result.exitCode, 0) << result.out << result.err;
    QFile zip(target);
    ASSERT_TRUE(zip.open(QIODevice::ReadOnly));
    // The zip's directory holds the entry names as plain text.
    EXPECT_TRUE(zip.readAll().contains("crashes/crash-hwio-monitor-20261016-100000.txt"));
}

// Plan 0060 A5 (ADR-0427): `hwio diag report` hides this computer's Bluetooth adapter address
// in every entry of the zip (searched after extracting: the zip is compressed), while `hwio
// doctor` shows it.
TEST_F(DiagCli, ReportHidesTheBluetoothAdapterAddress) {
#ifndef HWIO_TEST_OVERRIDES
    GTEST_SKIP() << "needs HWIO_TEST_OVERRIDES (HWIO_FAKE_BLE_SCENARIO)";
#endif
    const RunResult doctor = hwio({QStringLiteral("doctor")});
    EXPECT_NE(doctor.out.find("00:11:22:33:44:55"), std::string::npos) << doctor.out;
    const QString target = home() + QStringLiteral("/report.zip");
    const RunResult result =
        hwio({QStringLiteral("diag"), QStringLiteral("report"), QStringLiteral("-o"), target});
    ASSERT_EQ(result.exitCode, 0) << result.out << result.err;
    EXPECT_EQ(result.out.find("00:11:22:33:44:55"), std::string::npos) << result.out;
    QFile zip(target);
    ASSERT_TRUE(zip.open(QIODevice::ReadOnly));
    const QByteArray bytes = zip.readAll();
    mz_zip_archive archive{};
    mz_zip_zero_struct(&archive);
    ASSERT_NE(mz_zip_reader_init_mem(&archive, bytes.constData(),
                                     static_cast<std::size_t>(bytes.size()), 0),
              MZ_FALSE);
    bool summaryRedacted = false;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&archive); ++i) {
        mz_zip_archive_file_stat stat{};
        ASSERT_NE(mz_zip_reader_file_stat(&archive, i, &stat), MZ_FALSE);
        std::size_t size = 0;
        void* data = mz_zip_reader_extract_to_heap(&archive, i, &size, 0);
        const std::string entry(static_cast<const char*>(data), size);
        mz_free(data);
        const std::string name(&stat.m_filename[0]);
        for (const char* address : {"00:11:22:33:44:55", "001122334455"}) {
            EXPECT_EQ(entry.find(address), std::string::npos) << name << ": " << address;
        }
        if (name == "summary.txt") {
            summaryRedacted =
                entry.find("Adapter ready (fake0, <adapter address>)") != std::string::npos;
        }
    }
    mz_zip_reader_end(&archive);
    EXPECT_TRUE(summaryRedacted);
}

TEST_F(DiagCli, ReportToTheTerminalIsRefused) {
    const RunResult result =
        hwio({QStringLiteral("--json"), QStringLiteral("diag"), QStringLiteral("report"),
              QStringLiteral("-o"), QStringLiteral("-")});
    EXPECT_EQ(result.exitCode, 2);
    const auto all = envelopes(result.out);
    ASSERT_EQ(all.size(), 1U);
    EXPECT_EQ(all[0].value(QStringLiteral("error")).toObject().value(QStringLiteral("code")),
              QStringLiteral("usage.invalid_argument"));
}

TEST_F(DiagCli, ReportIntoAMissingFolderFails) {
    const RunResult result =
        hwio({QStringLiteral("--json"), QStringLiteral("diag"), QStringLiteral("report"),
              QStringLiteral("-o"), home() + QStringLiteral("/missing/report.zip")});
    EXPECT_EQ(result.exitCode, 3);
    const auto all = envelopes(result.out);
    ASSERT_EQ(all.size(), 1U);
    EXPECT_EQ(all[0].value(QStringLiteral("error")).toObject().value(QStringLiteral("code")),
              QStringLiteral("diag.report_write_failed"));
}

#ifndef _WIN32
TEST_F(DiagCli, CtrlCEndsTheCheckWith130) {
    useScenario(R"({"probes": [{"serialNumber": 801000001, "connectDelayMs": 4000}]})");
    QProcess process;
    process.setProcessEnvironment(fakeEnvironment());
    process.start(QStringLiteral(HWIO_CLI_EXECUTABLE),
                  {QStringLiteral("chester"), QStringLiteral("app"), QStringLiteral("check")});
    ASSERT_TRUE(process.waitForStarted(10000));
    QByteArray out;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!out.contains("Device power") && std::chrono::steady_clock::now() < deadline) {
        process.waitForReadyRead(100);
        out += process.readAllStandardOutput();
    }
    ASSERT_TRUE(out.contains("Device power")) << out.toStdString();
    ASSERT_EQ(::kill(static_cast<int>(process.processId()), SIGINT), 0);
    ASSERT_TRUE(process.waitForFinished(20000));
    EXPECT_EQ(process.exitCode(), 130);
}
#endif

} // namespace
