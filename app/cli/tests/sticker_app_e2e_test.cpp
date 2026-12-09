// End-to-end tests of `hwio sticker app` (plan/features/0058 B1, ADR-0409): the real `hwio`
// executable with the fake J-Link library's STM32WL model (a STICKER) - identification, flashing a
// file (and the prepared release from a local HTTP fixture, test-only HWIO_DESIGNATED_URL /
// _SHA256), the refusal of an image that writes the identity range, the Stop2 wake window, the
// erase scopes, the gated unlock, and the generic STM32WL part of `hwio stm32`. No NFC reader is
// used. (That flashing and the firmware-only erase keep `storage` is checked in memory by
// libs/device/tests/sticker_jlink_test.cpp: one CLI process cannot read the chip back.)

#include "cli_process.h"
#include "hex_builder.h"
#include "http_fixture.h"
#include "zip_builder.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QtContainerFwd>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#include <QDir>
#include <QLibraryInfo>
#endif

namespace {

using hwio::cli::test::CliProcess;
using hwio::cli::test::RunResult;
using hwio::firmware::test::HttpFixture;

std::vector<QJsonObject> envelopes(const std::string& out) {
    std::vector<QJsonObject> result;
    for (const QByteArray& line : QByteArray::fromStdString(out).split('\n')) {
        if (!line.isEmpty()) {
            result.push_back(QJsonDocument::fromJson(line).object());
        }
    }
    return result;
}

QJsonObject finalData(const RunResult& result) {
    const auto all = envelopes(result.out);
    return all.empty() ? QJsonObject() : all.back().value(QStringLiteral("data")).toObject();
}

QString errorCode(const RunResult& result) {
    const auto all = envelopes(result.out);
    return all.empty() ? QString()
                       : all.back()
                             .value(QStringLiteral("error"))
                             .toObject()
                             .value(QStringLiteral("code"))
                             .toString();
}

// Intel HEX: 4 bytes at 0x08000000 + `offset`.
QByteArray hexAt(std::uint16_t offset, std::uint16_t upper = 0x0800) {
    return QByteArray::fromStdString(hwio::firmware::test::linearAddress(upper) +
                                     hwio::firmware::test::hexRecord(0x00, offset, {1, 2, 3, 4}) +
                                     hwio::firmware::test::eofRecord());
}

QString sha256Hex(const QByteArray& bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

class StickerAppCli : public CliProcess {
protected:
    void SetUp() override {
        sticker(QStringLiteral(R"("rdp": 0)"));
        writeFile(QStringLiteral("fw.hex"), hexAt(0x0000));
        // A record in `storage` (0x0803C000): the upper half 0x0803, offset 0xC000.
        writeFile(QStringLiteral("storage.hex"), hexAt(0xC000, 0x0803));
    }

    // The probe's chip: a STICKER (STM32WLE5) with these extra keys.
    void sticker(const QString& keys) const {
        writeFile(QStringLiteral("scenario.json"),
                  QStringLiteral(R"({"probes": [{"serialNumber": 801000001,
                      "product": "Test Probe", "chip": {"family": "stm32wl", %1}}]})")
                      .arg(keys)
                      .toUtf8());
    }

    void writeFile(const QString& name, const QByteArray& bytes) const {
        ASSERT_TRUE(hwio::firmware::test::writeFile(path(name), bytes));
    }
    [[nodiscard]] QString path(const QString& name) const {
        return home() + QLatin1Char('/') + name;
    }

    [[nodiscard]] QProcessEnvironment fakeEnvironment() const {
        QProcessEnvironment env = environment();
        env.insert(QStringLiteral("HWIO_FAKE_JLINK_SCENARIO"),
                   path(QStringLiteral("scenario.json")));
        env.insert(QStringLiteral("HWIO_JLINK_LIBRARY"), QStringLiteral(HWIO_FAKE_JLINK_LIBRARY));
#ifdef _WIN32
        env.insert(QStringLiteral("PATH"),
                   QDir::toNativeSeparators(QLibraryInfo::path(QLibraryInfo::BinariesPath)));
#endif
        return env;
    }

    [[nodiscard]] RunResult hwio(const QStringList& args) const {
        return run(args, fakeEnvironment());
    }

    // Runs the child while this thread's event loop keeps running (the HTTP fixture lives here).
    [[nodiscard]] static RunResult runWithEvents(const QStringList& args,
                                                 const QProcessEnvironment& env) {
        QProcess process;
        process.setProcessEnvironment(env);
        process.start(QStringLiteral(HWIO_CLI_EXECUTABLE), args);
        RunResult result;
        if (!process.waitForStarted(10000)) {
            return result;
        }
        process.closeWriteChannel();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (process.state() != QProcess::NotRunning &&
               std::chrono::steady_clock::now() < deadline) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            process.waitForFinished(5);
        }
        result.exitCode = process.state() == QProcess::NotRunning ? process.exitCode() : -1;
        result.out = process.readAllStandardOutput().toStdString();
        result.err = process.readAllStandardError().toStdString();
        normalizeLineEnds(result);
        return result;
    }

    static QStringList app(const QStringList& args) {
        return QStringList{QStringLiteral("sticker"), QStringLiteral("app")} + args;
    }
    static QStringList jsonApp(const QStringList& args) {
        return QStringList{QStringLiteral("--json")} + app(args);
    }
};

TEST_F(StickerAppCli, InfoReportsTheChip) {
    const RunResult result = hwio(jsonApp({QStringLiteral("info")}));
    ASSERT_EQ(result.exitCode, 0) << result.out << result.err;
    const QJsonObject info = finalData(result);
    EXPECT_EQ(info.value(QStringLiteral("selected")).toString(), QStringLiteral("app"));
    EXPECT_TRUE(info.value(QStringLiteral("matches")).toBool());
    EXPECT_EQ(info.value(QStringLiteral("chip")).toString(), QStringLiteral("stm32wle5-256k"));
    EXPECT_EQ(info.value(QStringLiteral("family")).toString(), QStringLiteral("STM32WL"));
    EXPECT_EQ(info.value(QStringLiteral("devId")).toInt(), 0x497);
    EXPECT_EQ(info.value(QStringLiteral("flashKib")).toInt(), 256);
    EXPECT_EQ(info.value(QStringLiteral("rdp")).toInt(), 0);
    // ADR-0454: a protected STICKER is not offered an unlock.
    sticker(QStringLiteral(R"("rdp": 1)"));
    const RunResult locked = hwio(app({QStringLiteral("info")}));
    ASSERT_EQ(locked.exitCode, 0) << locked.err;
    EXPECT_NE(locked.out.find("not available yet"), std::string::npos) << locked.out;
}

// ADR-0410: after a flash the probe should be disconnected (the STICKER cannot sleep).
TEST_F(StickerAppCli, FlashAFileAndTheHint) {
    const RunResult result =
        hwio(jsonApp({QStringLiteral("flash"), path(QStringLiteral("fw.hex"))}));
    ASSERT_EQ(result.exitCode, 0) << result.out << result.err;
    const QJsonObject final = finalData(result);
    EXPECT_EQ(final.value(QStringLiteral("profile")).toString(), QStringLiteral("sticker"));
    EXPECT_EQ(final.value(QStringLiteral("target")).toString(), QStringLiteral("app"));
    EXPECT_EQ(final.value(QStringLiteral("hint")).toString(), QStringLiteral("disconnectProbe"));
    EXPECT_FALSE(final.value(QStringLiteral("erasedAll")).toBool());
    const RunResult human = hwio(app({QStringLiteral("flash"), path(QStringLiteral("fw.hex"))}));
    ASSERT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("Disconnect the J-Link and reinsert the battery"), std::string::npos)
        << human.out;
}

// ADR-0407 (D9): an image with records in `storage` is refused before any session opens.
TEST_F(StickerAppCli, AnImageThatWritesTheIdentityIsRefused) {
    const RunResult result =
        hwio(jsonApp({QStringLiteral("flash"), path(QStringLiteral("storage.hex"))}));
    EXPECT_NE(result.exitCode, 0);
    EXPECT_EQ(errorCode(result), QStringLiteral("firmware.out_of_range")) << result.out;
    EXPECT_NE(result.out.find("identity and settings"), std::string::npos) << result.out;
    // No probe was used.
    EXPECT_EQ(result.err.find("Using J-Link"), std::string::npos) << result.err;
}

// ADR-0410: the STICKER answers after the battery was reinserted; the CLI says so once.
TEST_F(StickerAppCli, WaitsForTheStickerToWake) {
    // 8 s after JLINKARM_Open: on the macOS ASan runner the first connect came after 2.5 s, when
    // the STICKER was already awake (the wake window is 60 s).
    sticker(QStringLiteral(R"("rdp": 0, "asleepUntilMs": 8000)"));
    const RunResult result = hwio(app({QStringLiteral("flash"), path(QStringLiteral("fw.hex"))}));
    ASSERT_EQ(result.exitCode, 0) << result.err;
    EXPECT_NE(result.err.find("The STICKER is asleep: remove the battery and insert it again"),
              std::string::npos)
        << result.err;
}

TEST_F(StickerAppCli, TheWakeWindowIsBounded) {
    sticker(QStringLiteral(R"("rdp": 0, "asleepUntilMs": 600000)"));
    const RunResult result =
        hwio(jsonApp({QStringLiteral("flash"), QStringLiteral("--wait-for-wake"),
                      QStringLiteral("1"), path(QStringLiteral("fw.hex"))}));
    EXPECT_EQ(errorCode(result), QStringLiteral("target.connect_failed")) << result.out;
    EXPECT_NE(result.out.find("insert it again"), std::string::npos) << result.out;
    // At most 300 s (ADR-0409).
    EXPECT_EQ(hwio(app({QStringLiteral("flash"), QStringLiteral("--wait-for-wake"),
                        QStringLiteral("301"), path(QStringLiteral("fw.hex"))}))
                  .exitCode,
              2);
}

// D11 / D10: `erase` keeps the identity; `--all` says what is lost, asks, and erases everything.
TEST_F(StickerAppCli, EraseScopes) {
    const RunResult code = hwio(jsonApp({QStringLiteral("erase")}));
    ASSERT_EQ(code.exitCode, 0) << code.out << code.err;
    EXPECT_EQ(finalData(code).value(QStringLiteral("scope")).toString(), QStringLiteral("code"));
    EXPECT_TRUE(finalData(code).value(QStringLiteral("identityKept")).toBool());
    EXPECT_EQ(finalData(code).value(QStringLiteral("operation")).toString(),
              QStringLiteral("eraseCode"));

    const RunResult unconfirmed = hwio(jsonApp({QStringLiteral("erase"), QStringLiteral("--all")}));
    EXPECT_EQ(errorCode(unconfirmed), QStringLiteral("usage.confirmation_required"))
        << unconfirmed.out;

    const RunResult all =
        hwio(jsonApp({QStringLiteral("erase"), QStringLiteral("--all"), QStringLiteral("--yes")}));
    ASSERT_EQ(all.exitCode, 0) << all.out << all.err;
    EXPECT_EQ(finalData(all).value(QStringLiteral("scope")).toString(), QStringLiteral("all"));
    EXPECT_FALSE(finalData(all).value(QStringLiteral("identityKept")).toBool());
    // The loss is printed also with --yes.
    EXPECT_NE(all.err.find("factory-blank"), std::string::npos) << all.err;
    EXPECT_NE(all.err.find("serial number, secret key, claim token, LoRaWAN keys"),
              std::string::npos)
        << all.err;
}

// ADR-0454: the unlock is not available before Phase 0 P0.4, with or without --yes.
TEST_F(StickerAppCli, UnlockIsNotAvailable) {
    sticker(QStringLiteral(R"("rdp": 1)"));
    for (const QStringList& args : {jsonApp({QStringLiteral("unlock")}),
                                    jsonApp({QStringLiteral("unlock"), QStringLiteral("--yes")})}) {
        const RunResult result = hwio(args);
        EXPECT_EQ(errorCode(result), QStringLiteral("target.unlock_not_available")) << result.out;
    }
    const RunResult generic =
        hwio({QStringLiteral("--json"), QStringLiteral("stm32"), QStringLiteral("unlock"),
              QStringLiteral("--chip"), QStringLiteral("stm32wle5-256k"), QStringLiteral("--yes")});
    EXPECT_EQ(errorCode(generic), QStringLiteral("target.unlock_not_available")) << generic.out;
    // A protected STICKER is not flashed; the error offers no unlock.
    const RunResult flashed = hwio(app({QStringLiteral("flash"), path(QStringLiteral("fw.hex"))}));
    EXPECT_NE(flashed.exitCode, 0);
    EXPECT_NE(flashed.err.find("serial number, keys and configuration"), std::string::npos)
        << flashed.err;
    EXPECT_EQ(flashed.err.find("sticker app unlock"), std::string::npos) << flashed.err;
}

TEST_F(StickerAppCli, Reset) {
    EXPECT_EQ(hwio(app({QStringLiteral("reset")})).exitCode, 0);
    EXPECT_EQ(hwio(app({QStringLiteral("reset"), QStringLiteral("--halt")})).exitCode, 0);
}

// ADR-0406: the generic part; it works with the generic texts and has no storage protection.
TEST_F(StickerAppCli, GenericStm32wlPart) {
    const RunResult chips =
        hwio({QStringLiteral("--json"), QStringLiteral("stm32"), QStringLiteral("chips")});
    ASSERT_EQ(chips.exitCode, 0) << chips.err;
    const QJsonArray list = finalData(chips).value(QStringLiteral("chips")).toArray();
    ASSERT_EQ(list.size(), 10);
    const QJsonObject wl = list.at(9).toObject();
    EXPECT_EQ(wl.value(QStringLiteral("id")).toString(), QStringLiteral("stm32wle5-256k"));
    EXPECT_EQ(wl.value(QStringLiteral("family")).toString(), QStringLiteral("STM32WL"));
    EXPECT_EQ(wl.value(QStringLiteral("devId")).toInt(), 0x497);
    EXPECT_TRUE(wl.value(QStringLiteral("dataEepromBytes")).isNull());
    const RunResult flashed =
        hwio({QStringLiteral("--json"), QStringLiteral("stm32"), QStringLiteral("flash"),
              QStringLiteral("--chip"), QStringLiteral("stm32wle5-256k"),
              path(QStringLiteral("storage.hex"))});
    EXPECT_EQ(flashed.exitCode, 0) << flashed.out << flashed.err;
}

// ADR-0408: `flash` without FILE downloads the prepared release (name and version first),
// verifies it and caches it.
TEST_F(StickerAppCli, FlashThePreparedRelease) {
#ifndef HWIO_TEST_OVERRIDES
    GTEST_SKIP() << "needs HWIO_TEST_OVERRIDES (HWIO_DESIGNATED_URL)";
#endif
    HttpFixture http;
    ASSERT_TRUE(http.listening());
    const QByteArray hex = hexAt(0x0000);
    http.set(QStringLiteral("/chester/sticker.hex"), HttpFixture::Response::ok(hex));
    QProcessEnvironment env = fakeEnvironment();
    env.insert(QStringLiteral("HWIO_DESIGNATED_URL"),
               http.baseUrl() + QStringLiteral("/sticker.hex"));
    env.insert(QStringLiteral("HWIO_DESIGNATED_SHA256"), sha256Hex(hex));
    const RunResult first = runWithEvents(jsonApp({QStringLiteral("flash")}), env);
    ASSERT_EQ(first.exitCode, 0) << first.out << first.err;
    const QJsonObject image = finalData(first).value(QStringLiteral("image")).toObject();
    EXPECT_EQ(image.value(QStringLiteral("source")).toString(), QStringLiteral("designated"));
    EXPECT_EQ(image.value(QStringLiteral("name")).toString(), QStringLiteral("STICKER"));
    EXPECT_EQ(image.value(QStringLiteral("version")).toString(), QStringLiteral("2.0.0"));
    const RunResult second = runWithEvents(app({QStringLiteral("flash")}), env);
    ASSERT_EQ(second.exitCode, 0) << second.err;
    EXPECT_NE(second.err.find("Prepared firmware: STICKER 2.0.0"), std::string::npos) << second.err;
    EXPECT_NE(second.err.find("STICKER 2.0.0 (cached"), std::string::npos) << second.err;
    EXPECT_EQ(http.requests(QStringLiteral("/chester/sticker.hex")), 1);
}

} // namespace
