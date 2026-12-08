// End-to-end tests of `hwio sticker db …` (plan 0068 step E1, ADR-0467, ADR-0468) and of the CLI
// part of ADR-0469 (per-device LoRaWAN settings out of a batch; LoRaWAN keys only from a file).
// Every child runs with the private database of cli_process.h (HWIO_STICKER_TEST_DB, the fake
// keychain) and the simulated PC/SC reader and STICKER (tests/nfc_scenarios).
//
// Security (ADR-0468): no key - secret, vendor or LoRaWAN; lower- or upper-case hex or base64 - in
// any stdout, stderr, --json or log file of a `db` command; only the file written by
// `export --with-keys` has keys.

#include "cli_process.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"

#include <QByteArray>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using hwio::cli::test::CliProcess;
using hwio::cli::test::RunResult;

const QString keys = QStringLiteral(HWIO_NFC_SCENARIOS_DIR "/keys.csv");
constexpr std::uint32_t serial = 2162190413;
const QString serialText = QStringLiteral("2162190413");

// The keys of keys.csv (the fake STICKER's), keys only these tests use and the fake STICKER's
// LoRaWAN key (fake_st25dv.cpp).
constexpr const char* secretHex = "000102030405060708090a0b0c0d0e0f";
constexpr const char* vendorHex = "101112131415161718191a1b1c1d1e1f";
constexpr const char* otherSecretHex = "a1b2c3d4e5f60718293a4b5c6d7e8f90";
constexpr const char* otherVendorHex = "0f1e2d3c4b5a69788796a5b4c3d2e1f0";
constexpr const char* lorawanKeyHex = "2b7e151628aed2a6abf7158809cf4f3c";

// Every spelling of every key that must never appear in an output.
std::vector<std::string> keySpellings() {
    std::vector<std::string> out;
    for (const char* hex : {secretHex, vendorHex, otherSecretHex, otherVendorHex, lorawanKeyHex}) {
        const QByteArray lower(hex);
        out.push_back(lower.toStdString());
        out.push_back(lower.toUpper().toStdString());
        out.push_back(QByteArray::fromHex(lower).toBase64().toStdString());
        // Partial leaks: the first half of the key.
        out.push_back(lower.left(16).toStdString());
        out.push_back(lower.left(16).toUpper().toStdString());
    }
    return out;
}

void expectNoKeys(const std::string& text, const std::string& where) {
    for (const std::string& key : keySpellings()) {
        EXPECT_EQ(text.find(key), std::string::npos) << where << " contains " << key;
    }
}

void expectNoKeys(const RunResult& result) {
    expectNoKeys(result.out, "stdout");
    expectNoKeys(result.err, "stderr");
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

QString errorMessage(const RunResult& result) {
    return lastEnvelope(result.out)
        .value(QStringLiteral("error"))
        .toObject()
        .value(QStringLiteral("message"))
        .toString();
}

QJsonObject data(const RunResult& result) {
    return lastEnvelope(result.out).value(QStringLiteral("data")).toObject();
}

QByteArray readBytes(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeBytes(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

std::string hexOf(const std::optional<hwio::crypto::SecretKey>& key) {
    return key ? key->toHexForStorage() : std::string();
}

class StickerDbCli : public CliProcess {
protected:
    void TearDown() override {
        // The log files of every child of the test (cli_process.h: private data folder).
        QDirIterator files(logDir(), QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString file = files.next();
            expectNoKeys(readBytes(file).toStdString(), file.toStdString());
        }
    }

    // `hwio ARGS` on the fake STICKER; every output is checked for keys.
    [[nodiscard]] RunResult hwio(const QStringList& args, const QByteArray& input = {},
                                 const char* scenario = "sticker.json") const {
        RunResult result = run(args, scenarioEnvironment(scenario), input);
        expectNoKeys(result);
        return result;
    }

    [[nodiscard]] RunResult db(QStringList args, const QByteArray& input = {}) const {
        args.prepend(QStringLiteral("db"));
        args.prepend(QStringLiteral("sticker"));
        return hwio(args, input);
    }

    [[nodiscard]] RunResult dbJson(QStringList args, const QByteArray& input = {}) const {
        args.prepend(QStringLiteral("db"));
        args.prepend(QStringLiteral("sticker"));
        args.prepend(QStringLiteral("--json"));
        return hwio(args, input);
    }

    void importKeys() const {
        const RunResult imported = db({QStringLiteral("import"), keys, QStringLiteral("--yes")});
        ASSERT_EQ(imported.exitCode, 0) << imported.err << imported.out;
    }

    [[nodiscard]] QProcessEnvironment scenarioEnvironment(const char* scenario) const {
        QProcessEnvironment env = environment();
        env.insert(QStringLiteral("HWIO_FAKE_NFC_SCENARIO"),
                   QStringLiteral(HWIO_NFC_SCENARIOS_DIR "/") + QString::fromLatin1(scenario));
        return env;
    }

    // The children's database (opened between two runs, never while one runs).
    [[nodiscard]] hwio::Result<std::unique_ptr<hwio::stickerdb::StickerDatabase>>
    openDatabase() const {
        hwio::stickerdb::StickerDatabase::Options options;
        options.directory =
            std::filesystem::path((home() + QStringLiteral("/stickerdb")).toStdU16String());
        return hwio::stickerdb::StickerDatabase::open(std::move(options));
    }

    [[nodiscard]] std::optional<hwio::stickerdb::StickerSummary> saved(std::uint32_t s) const {
        auto database = openDatabase();
        if (!database) {
            ADD_FAILURE() << "database not opened";
            return std::nullopt;
        }
        auto found = (*database)->find(s).get();
        return found ? *found : std::nullopt;
    }

    [[nodiscard]] hwio::sticker::DeviceKeys savedKeys(std::uint32_t s) const {
        auto database = openDatabase();
        if (!database) {
            ADD_FAILURE() << "database not opened";
            return {};
        }
        auto found = (*database)->findKeys(s).get();
        if (!found || !*found) {
            return {};
        }
        return std::move(**found);
    }

    // A key file in the test's folder.
    [[nodiscard]] QString keyFile(const char* name, const QByteArray& content) const {
        const QString path = home() + QStringLiteral("/") + QString::fromLatin1(name);
        EXPECT_TRUE(writeBytes(path, content));
        return path;
    }
};

// ---- list, show ---------------------------------------------------------------------------------

TEST_F(StickerDbCli, ListAndShowGiveTheKeyStateNeverAKey) {
    const RunResult empty = db({QStringLiteral("list")});
    ASSERT_EQ(empty.exitCode, 0) << empty.err;
    EXPECT_EQ(empty.out, "No saved STICKERs.\n");
    importKeys();

    const RunResult human = db({QStringLiteral("list")});
    ASSERT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("SERIAL"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("2162190413  Front door  key saved"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("fake; test"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("Saved STICKERs: 1 (with a key: 1)."), std::string::npos) << human.out;

    const RunResult json = dbJson({QStringLiteral("list")});
    ASSERT_EQ(json.exitCode, 0) << json.err;
    EXPECT_EQ(data(json).value(QStringLiteral("count")).toInt(), 1);
    const QJsonObject row = data(json).value(QStringLiteral("stickers")).toArray().at(0).toObject();
    EXPECT_EQ(row.value(QStringLiteral("serial")).toInteger(), serial);
    EXPECT_EQ(row.value(QStringLiteral("name")).toString(), QStringLiteral("Front door"));
    EXPECT_EQ(row.value(QStringLiteral("tags")).toArray().size(), 2);
    EXPECT_EQ(row.value(QStringLiteral("keyState")).toString(), QStringLiteral("saved"));
    EXPECT_TRUE(row.value(QStringLiteral("vendorKey")).toBool());
    EXPECT_TRUE(row.value(QStringLiteral("lastSeen")).isNull()); // never read
    // No field of a row is a key.
    for (const QString& field : row.keys()) {
        EXPECT_FALSE(field.contains(QStringLiteral("secret"), Qt::CaseInsensitive))
            << field.toStdString();
    }

    const RunResult tagged =
        dbJson({QStringLiteral("list"), QStringLiteral("--tag"), QStringLiteral("TEST")});
    EXPECT_EQ(data(tagged).value(QStringLiteral("count")).toInt(), 1) << tagged.out;
    const RunResult none =
        dbJson({QStringLiteral("list"), QStringLiteral("--tag"), QStringLiteral("nope")});
    EXPECT_EQ(data(none).value(QStringLiteral("count")).toInt(), 0) << none.out;

    const RunResult show = db({QStringLiteral("show"), serialText});
    ASSERT_EQ(show.exitCode, 0) << show.err;
    EXPECT_NE(show.out.find("key saved, vendor key saved"), std::string::npos) << show.out;
    EXPECT_NE(show.out.find("Front door"), std::string::npos) << show.out;
    const RunResult showJson = dbJson({QStringLiteral("show"), serialText});
    ASSERT_EQ(showJson.exitCode, 0) << showJson.err;
    EXPECT_EQ(data(showJson).value(QStringLiteral("keyState")).toString(), QStringLiteral("saved"));
    EXPECT_FALSE(data(showJson).contains(QStringLiteral("log")));

    const RunResult unknown = dbJson({QStringLiteral("show"), QStringLiteral("123")});
    EXPECT_EQ(errorCode(unknown), QStringLiteral("sticker.unknown_device")) << unknown.out;
    EXPECT_TRUE(errorMessage(unknown).contains(QStringLiteral("123"))) << unknown.out;
    EXPECT_NE(unknown.exitCode, 0);
    EXPECT_EQ(dbJson({QStringLiteral("show"), QStringLiteral("0")}).exitCode, 2);
    EXPECT_EQ(dbJson({QStringLiteral("show"), QStringLiteral("abc")}).exitCode, 2);
}

TEST_F(StickerDbCli, ShowLogListsReadsWithoutLoRaWANKeys) {
    importKeys();
    // `batch scan` records the configuration it read (ADR-0466).
    const RunResult read =
        hwio({QStringLiteral("sticker"), QStringLiteral("batch"), QStringLiteral("scan"),
              QStringLiteral("--count"), QStringLiteral("1")});
    ASSERT_EQ(read.exitCode, 0) << read.err << read.out;
    const RunResult json = dbJson({QStringLiteral("show"), serialText, QStringLiteral("--log")});
    ASSERT_EQ(json.exitCode, 0) << json.err;
    EXPECT_EQ(data(json).value(QStringLiteral("firmware")).toString(), QStringLiteral("2.0.0"));
    EXPECT_FALSE(data(json).value(QStringLiteral("lastSeen")).isNull());
    const QJsonArray log = data(json).value(QStringLiteral("log")).toArray();
    ASSERT_FALSE(log.isEmpty()) << json.out;
    // The open is logged first (firmware only), then the configuration of the scan.
    const QJsonObject last = log.last().toObject();
    EXPECT_EQ(last.value(QStringLiteral("kind")).toString(), QStringLiteral("read"));
    EXPECT_TRUE(last.value(QStringLiteral("base")).toBool());
    const QJsonObject changes = last.value(QStringLiteral("changes")).toObject();
    EXPECT_TRUE(changes.contains(QStringLiteral("application.interval_report"))) << json.out;
    for (const char* key : {"lorawan.lrw_nwkkey", "lorawan.radio_appkey"}) {
        EXPECT_FALSE(changes.contains(QString::fromLatin1(key))) << key;
    }
    const RunResult human = db({QStringLiteral("show"), serialText, QStringLiteral("--log")});
    ASSERT_EQ(human.exitCode, 0) << human.err;
    EXPECT_NE(human.out.find("Change log (oldest first):"), std::string::npos) << human.out;
    EXPECT_NE(human.out.find("application.interval_report = 900"), std::string::npos) << human.out;
}

// ---- add ----------------------------------------------------------------------------------------

TEST_F(StickerDbCli, AddReadsTheKeyFromAFileAndTheStickerCanBeUsed) {
    const QString secret = keyFile("secret.key", QByteArray(secretHex) + "\r\n");
    const RunResult added = dbJson(
        {QStringLiteral("add"), serialText, QStringLiteral("--name"), QStringLiteral("Front door"),
         QStringLiteral("--tag"), QStringLiteral("hall"), QStringLiteral("--tag"),
         QStringLiteral("first"), QStringLiteral("--secret-key-file"), secret});
    ASSERT_EQ(added.exitCode, 0) << added.err << added.out;
    EXPECT_TRUE(data(added).value(QStringLiteral("created")).toBool());
    EXPECT_EQ(data(added).value(QStringLiteral("keyState")).toString(), QStringLiteral("saved"));
    EXPECT_FALSE(data(added).value(QStringLiteral("vendorKey")).toBool());
    EXPECT_EQ(data(added).value(QStringLiteral("tags")).toArray().size(), 2);
    EXPECT_EQ(hexOf(savedKeys(serial).secretKey), secretHex);
    const RunResult info = hwio({QStringLiteral("sticker"), QStringLiteral("info")});
    ASSERT_EQ(info.exitCode, 0) << info.err << info.out;
    EXPECT_NE(info.out.find("2162190413  (Front door)"), std::string::npos) << info.out;

    // Saved already, nothing given: refused.
    const RunResult again = dbJson({QStringLiteral("add"), serialText});
    EXPECT_EQ(again.exitCode, 2) << again.out;
}

TEST_F(StickerDbCli, AddReadsAKeyFromStdin) {
    const RunResult added = dbJson({QStringLiteral("add"), QStringLiteral("123"),
                                    QStringLiteral("--vendor-key-file"), QStringLiteral("-")},
                                   QByteArray("  ") + QByteArray(otherVendorHex).toUpper() + "\n");
    ASSERT_EQ(added.exitCode, 0) << added.err << added.out;
    EXPECT_EQ(data(added).value(QStringLiteral("keyState")).toString(), QStringLiteral("none"));
    EXPECT_TRUE(data(added).value(QStringLiteral("vendorKey")).toBool());
    const hwio::sticker::DeviceKeys stored = savedKeys(123);
    EXPECT_EQ(hexOf(stored.vendorKey), otherVendorHex);
    EXPECT_FALSE(stored.secretKey);

    // stdin for both keys: refused before anything is stored.
    const RunResult both =
        dbJson({QStringLiteral("add"), QStringLiteral("124"), QStringLiteral("--secret-key-file"),
                QStringLiteral("-"), QStringLiteral("--vendor-key-file"), QStringLiteral("-")},
               QByteArray(otherSecretHex));
    EXPECT_EQ(both.exitCode, 2) << both.out;
    EXPECT_FALSE(saved(124));
}

TEST_F(StickerDbCli, AddRefusesABadKeyFileWithoutQuotingIt) {
    // A key with one digit too many: refused, nothing stored, the content never quoted.
    const QString bad = keyFile("bad.key", QByteArray(otherSecretHex) + "a\n");
    const RunResult refused = dbJson(
        {QStringLiteral("add"), QStringLiteral("125"), QStringLiteral("--secret-key-file"), bad});
    EXPECT_EQ(refused.exitCode, 2) << refused.out;
    EXPECT_EQ(errorCode(refused), QStringLiteral("usage.invalid_argument"));
    EXPECT_FALSE(saved(125));
    const QString zero = keyFile("zero.key", QByteArray(32, '0'));
    EXPECT_EQ(dbJson({QStringLiteral("add"), QStringLiteral("125"),
                      QStringLiteral("--secret-key-file"), zero})
                  .exitCode,
              2);
    const QString large = keyFile("large.key", QByteArray(4096, 'a'));
    EXPECT_EQ(dbJson({QStringLiteral("add"), QStringLiteral("125"),
                      QStringLiteral("--secret-key-file"), large})
                  .exitCode,
              2);
    const RunResult missing =
        dbJson({QStringLiteral("add"), QStringLiteral("125"), QStringLiteral("--secret-key-file"),
                home() + QStringLiteral("/missing.key")});
    EXPECT_EQ(errorCode(missing), QStringLiteral("io.read_failed")) << missing.out;
    EXPECT_FALSE(saved(125));
}

// ADR-0468, D24: there is no option that takes a key as an argument.
TEST_F(StickerDbCli, AKeyCannotBeGivenAsAnArgument) {
    for (const char* option : {"--secret-key", "--key", "--vendor-key", "--secret"}) {
        // Not hwio(): CLI11 names the unexpected argument in its message.
        const RunResult refused =
            run({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("db"),
                 QStringLiteral("add"), QStringLiteral("126"), QString::fromLatin1(option),
                 QString::fromLatin1(otherSecretHex)},
                scenarioEnvironment("sticker.json"));
        EXPECT_EQ(refused.exitCode, 2) << option << refused.out;
    }
    EXPECT_FALSE(saved(126));
    const RunResult help = hwio({QStringLiteral("sticker"), QStringLiteral("db"),
                                 QStringLiteral("add"), QStringLiteral("--help")});
    EXPECT_EQ(help.exitCode, 0) << help.err;
    EXPECT_NE(help.out.find("--secret-key-file"), std::string::npos) << help.out;
    EXPECT_EQ(help.out.find("--secret-key "), std::string::npos) << help.out;
}

// D23: a STICKER read without a key is saved without one; `add` gives it its key.
TEST_F(StickerDbCli, AddGivesASavedStickerItsKey) {
    const RunResult unknown =
        hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("info")});
    EXPECT_EQ(errorCode(unknown), QStringLiteral("sticker.unknown_device")) << unknown.out;
    ASSERT_TRUE(saved(serial));
    const QString secret = keyFile("secret.key", QByteArray(secretHex));
    const RunResult added =
        dbJson({QStringLiteral("add"), serialText, QStringLiteral("--name"), QStringLiteral("Door"),
                QStringLiteral("--secret-key-file"), secret});
    ASSERT_EQ(added.exitCode, 0) << added.err << added.out;
    EXPECT_FALSE(data(added).value(QStringLiteral("created")).toBool());
    EXPECT_EQ(data(added).value(QStringLiteral("name")).toString(), QStringLiteral("Door"));
    EXPECT_EQ(data(added).value(QStringLiteral("firmware")).toString(), QStringLiteral("2.0.0"));
    const RunResult info = hwio({QStringLiteral("sticker"), QStringLiteral("info")});
    EXPECT_EQ(info.exitCode, 0) << info.err << info.out;

    // Replacing the saved key asks first; refused without a terminal and --yes.
    const QString other = keyFile("other.key", QByteArray(otherSecretHex));
    const RunResult asked =
        dbJson({QStringLiteral("add"), serialText, QStringLiteral("--secret-key-file"), other});
    EXPECT_EQ(errorCode(asked), QStringLiteral("usage.confirmation_required")) << asked.out;
    EXPECT_EQ(hexOf(savedKeys(serial).secretKey), secretHex);
    const RunResult replaced =
        dbJson({QStringLiteral("add"), serialText, QStringLiteral("--secret-key-file"), other,
                QStringLiteral("--tag"), QStringLiteral("spare"), QStringLiteral("--yes")});
    ASSERT_EQ(replaced.exitCode, 0) << replaced.err << replaced.out;
    EXPECT_EQ(hexOf(savedKeys(serial).secretKey), otherSecretHex);
    EXPECT_EQ(data(replaced).value(QStringLiteral("tags")).toArray().size(), 1);
}

// ---- rename, tag
// ----------------------------------------------------------------------------------

TEST_F(StickerDbCli, RenameAndTag) {
    importKeys();
    const RunResult renamed =
        dbJson({QStringLiteral("rename"), serialText, QStringLiteral("Back door")});
    ASSERT_EQ(renamed.exitCode, 0) << renamed.err;
    EXPECT_EQ(saved(serial).value_or(hwio::stickerdb::StickerSummary{}).name, "Back door");
    const RunResult cleared = db({QStringLiteral("rename"), serialText, QString()});
    ASSERT_EQ(cleared.exitCode, 0) << cleared.err;
    EXPECT_EQ(saved(serial).value_or(hwio::stickerdb::StickerSummary{}).name, "");
    EXPECT_EQ(
        errorCode(dbJson({QStringLiteral("rename"), QStringLiteral("123"), QStringLiteral("x")})),
        QStringLiteral("sticker.unknown_device"));

    // keys.csv: tags "test" and "fake". -TAG is case-insensitive; the order counts.
    const RunResult tagged =
        dbJson({QStringLiteral("tag"), serialText, QStringLiteral("+roof"), QStringLiteral("-FAKE"),
                QStringLiteral("+north"), QStringLiteral("-north")});
    ASSERT_EQ(tagged.exitCode, 0) << tagged.err << tagged.out;
    const QJsonArray tags = data(tagged).value(QStringLiteral("tags")).toArray();
    ASSERT_EQ(tags.size(), 2) << tagged.out;
    EXPECT_TRUE(tags.contains(QStringLiteral("roof")));
    EXPECT_TRUE(tags.contains(QStringLiteral("test")));
    const RunResult human = db({QStringLiteral("tag"), serialText, QStringLiteral("+Roof")});
    ASSERT_EQ(human.exitCode, 0) << human.err << human.out;
    EXPECT_EQ(human.out, "Tags of STICKER 2162190413: roof; test\n");
    // A change may start with -h; -h / --help alone print the help.
    const RunResult home =
        db({QStringLiteral("tag"), serialText, QStringLiteral("+home"), QStringLiteral("-home")});
    ASSERT_EQ(home.exitCode, 0) << home.err << home.out;
    EXPECT_EQ(home.out, "Tags of STICKER 2162190413: roof; test\n");
    for (const QStringList& args :
         {QStringList{QStringLiteral("tag"), QStringLiteral("--help")},
          QStringList{QStringLiteral("tag"), serialText, QStringLiteral("-h")}}) {
        const RunResult help = db(args);
        EXPECT_EQ(help.exitCode, 0) << help.err << help.out;
        EXPECT_NE(help.out.find("+TAG adds TAG"), std::string::npos) << help.out;
    }
    EXPECT_EQ(dbJson({QStringLiteral("tag"), serialText}).exitCode, 2);
    EXPECT_EQ(dbJson({QStringLiteral("tag"), serialText, QStringLiteral("plain")}).exitCode, 2);
    EXPECT_EQ(
        dbJson({QStringLiteral("tag"), serialText, QStringLiteral("+a"), QStringLiteral("--json")})
            .exitCode,
        2);
    EXPECT_EQ(
        errorCode(dbJson({QStringLiteral("tag"), QStringLiteral("123"), QStringLiteral("+a")})),
        QStringLiteral("sticker.unknown_device"));
}

// ---- delete
// ---------------------------------------------------------------------------------------

TEST_F(StickerDbCli, DeleteAsksAndNamesTheLoss) {
    importKeys();
    // No terminal and no --yes: refused, nothing deleted.
    const RunResult refused = dbJson({QStringLiteral("delete"), serialText});
    EXPECT_EQ(refused.exitCode, 2) << refused.out;
    EXPECT_EQ(errorCode(refused), QStringLiteral("usage.confirmation_required"));
    EXPECT_TRUE(saved(serial));
    // An unknown serial: nothing deleted.
    const RunResult unknown = dbJson(
        {QStringLiteral("delete"), serialText, QStringLiteral("999"), QStringLiteral("--yes")});
    EXPECT_EQ(errorCode(unknown), QStringLiteral("sticker.unknown_device")) << unknown.out;
    EXPECT_TRUE(errorMessage(unknown).contains(QStringLiteral("999")));
    EXPECT_TRUE(saved(serial));

    const RunResult deleted =
        dbJson({QStringLiteral("delete"), serialText, QStringLiteral("--yes")});
    ASSERT_EQ(deleted.exitCode, 0) << deleted.err << deleted.out;
    EXPECT_EQ(data(deleted).value(QStringLiteral("deleted")).toInt(), 1);
    EXPECT_FALSE(saved(serial));
    EXPECT_FALSE(savedKeys(serial).secretKey);
    EXPECT_EQ(dbJson({QStringLiteral("delete")}).exitCode, 2);
}

// ---- export, import
// -------------------------------------------------------------------------------

TEST_F(StickerDbCli, ExportWithoutKeysHasNoneAndRefusesToReplaceAFile) {
    importKeys();
    QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("stickers.csv"));
    const RunResult exported = dbJson({QStringLiteral("export"), file});
    ASSERT_EQ(exported.exitCode, 0) << exported.err << exported.out;
    EXPECT_EQ(data(exported).value(QStringLiteral("rows")).toInt(), 1);
    EXPECT_FALSE(data(exported).value(QStringLiteral("withKeys")).toBool());
    EXPECT_TRUE(exported.err.empty()) << exported.err; // no plain-text warning
    const QByteArray csv = readBytes(file);
    EXPECT_TRUE(csv.startsWith("serial,name,secret_key")) << csv.toStdString();
    EXPECT_TRUE(csv.contains("2162190413,Front door")) << csv.toStdString();
    expectNoKeys(csv.toStdString(), "export without keys");

    // An existing file is not replaced without --force; a symbolic link never.
    const RunResult exists =
        dbJson({QStringLiteral("export"), file, QStringLiteral("--with-keys")});
    EXPECT_EQ(errorCode(exists), QStringLiteral("io.file_exists")) << exists.out;
    expectNoKeys(readBytes(file).toStdString(), "the file not replaced");
    const RunResult forced = dbJson(
        {QStringLiteral("export"), file, QStringLiteral("--force"), QStringLiteral("--no-tags")});
    ASSERT_EQ(forced.exitCode, 0) << forced.err << forced.out;
    EXPECT_FALSE(readBytes(file).contains("test")) << readBytes(file).toStdString();
#ifndef _WIN32
    const QString link = dir.filePath(QStringLiteral("link.csv"));
    ASSERT_TRUE(QFile::link(file, link));
    const RunResult linked = dbJson({QStringLiteral("export"), link, QStringLiteral("--force")});
    EXPECT_EQ(errorCode(linked), QStringLiteral("cli.file_is_symlink")) << linked.out;
#endif

    EXPECT_EQ(dbJson({QStringLiteral("export"), dir.filePath(QStringLiteral("v.csv")),
                      QStringLiteral("--vendor-keys")})
                  .exitCode,
              2);
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("v.csv"))));
    const RunResult noTag = dbJson({QStringLiteral("export"), dir.filePath(QStringLiteral("t.csv")),
                                    QStringLiteral("--tag"), QStringLiteral("nope")});
    EXPECT_EQ(noTag.exitCode, 2) << noTag.out;
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("t.csv"))));
}

TEST_F(StickerDbCli, ExportWithKeysAndImportRoundTrip) {
    importKeys();
    const QString secret = keyFile("secret.key", QByteArray(otherSecretHex));
    ASSERT_EQ(db({QStringLiteral("add"), QStringLiteral("777"), QStringLiteral("--name"),
                  QStringLiteral("Garage"), QStringLiteral("--tag"), QStringLiteral("north"),
                  QStringLiteral("--secret-key-file"), secret})
                  .exitCode,
              0);
    QTemporaryDir dir;
    const QString withKeys = dir.filePath(QStringLiteral("keys.csv"));
    const RunResult exported =
        db({QStringLiteral("export"), withKeys, QStringLiteral("--with-keys")});
    ASSERT_EQ(exported.exitCode, 0) << exported.err << exported.out;
    EXPECT_NE(exported.err.find("contains the secret keys in plain text"), std::string::npos)
        << exported.err;
    const QByteArray csv = readBytes(withKeys);
    EXPECT_TRUE(csv.contains(secretHex)) << csv.toStdString();
    EXPECT_TRUE(csv.contains(otherSecretHex)) << csv.toStdString();
    EXPECT_FALSE(csv.contains(vendorHex)) << csv.toStdString(); // vendor keys: own tick

    const QString all = dir.filePath(QStringLiteral("all.csv"));
    const RunResult json = dbJson({QStringLiteral("export"), all, QStringLiteral("--with-keys"),
                                   QStringLiteral("--vendor-keys")});
    ASSERT_EQ(json.exitCode, 0) << json.err << json.out;
    EXPECT_EQ(data(json).value(QStringLiteral("rows")).toInt(), 2);
    EXPECT_EQ(data(json).value(QStringLiteral("withSecretKey")).toInt(), 2);
    EXPECT_TRUE(data(json).value(QStringLiteral("completeKeyBackup")).toBool());
    EXPECT_TRUE(readBytes(all).contains(vendorHex));

    const QString north = dir.filePath(QStringLiteral("north.csv"));
    const RunResult byTag = dbJson({QStringLiteral("export"), north, QStringLiteral("--with-keys"),
                                    QStringLiteral("--tag"), QStringLiteral("north")});
    ASSERT_EQ(byTag.exitCode, 0) << byTag.err << byTag.out;
    EXPECT_EQ(data(byTag).value(QStringLiteral("rows")).toInt(), 1);
    EXPECT_FALSE(readBytes(north).contains(secretHex));

    // Round trip: delete everything, import the export with keys.
    ASSERT_EQ(
        db({QStringLiteral("delete"), serialText, QStringLiteral("777"), QStringLiteral("--yes")})
            .exitCode,
        0);
    const RunResult imported = dbJson({QStringLiteral("import"), all, QStringLiteral("--yes")});
    ASSERT_EQ(imported.exitCode, 0) << imported.err << imported.out;
    EXPECT_EQ(data(imported).value(QStringLiteral("added")).toInt(), 2);
    const hwio::sticker::DeviceKeys front = savedKeys(serial);
    EXPECT_EQ(hexOf(front.secretKey), secretHex);
    EXPECT_EQ(hexOf(front.vendorKey), vendorHex);
    EXPECT_EQ(hexOf(savedKeys(777).secretKey), otherSecretHex);
    const auto garage = saved(777);
    ASSERT_TRUE(garage.has_value());
    EXPECT_EQ(garage.value_or(hwio::stickerdb::StickerSummary{}).name, "Garage");
    EXPECT_EQ(garage.value_or(hwio::stickerdb::StickerSummary{}).tags,
              std::vector<std::string>{"north"});
    const RunResult info = hwio({QStringLiteral("sticker"), QStringLiteral("info")});
    EXPECT_EQ(info.exitCode, 0) << info.err << info.out;
}

// ---- ADR-0469
// -------------------------------------------------------------------------------------

TEST_F(StickerDbCli, BatchChangeRefusesTheSettingsOfOneSticker) {
    importKeys();
    for (const QString& assignment :
         {QStringLiteral("lorawan.radio_deveui=0011223344556677"),
          QStringLiteral("lrw_joineui=70b3d57ed0000001"),
          QStringLiteral("lorawan.lrw_devaddr=26011bda"),
          QStringLiteral("lorawan.lrw_nwkkey=") + QString::fromLatin1(otherSecretHex),
          QStringLiteral("radio_appkey=") + QString::fromLatin1(otherSecretHex),
          QStringLiteral("lrw_nwkskey=") + QString::fromLatin1(otherSecretHex),
          QStringLiteral("lorawan.lrw_appskey=") + QString::fromLatin1(otherSecretHex)}) {
        const RunResult refused =
            hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
                  QStringLiteral("change"), assignment, QStringLiteral("--count"),
                  QStringLiteral("1"), QStringLiteral("--yes")});
        EXPECT_EQ(refused.exitCode, 2) << refused.out;
        EXPECT_EQ(errorCode(refused), QStringLiteral("usage.invalid_argument"));
        EXPECT_TRUE(errorMessage(refused).contains(QStringLiteral("belong to one STICKER")))
            << refused.out;
    }
}

TEST_F(StickerDbCli, BatchChangeLeavesTheSettingsOfOneStickerOutOfAFile) {
    importKeys();
    // A configuration with the fake's own interval, a DevEUI and a LoRaWAN key (proto3 JSON).
    const QByteArray appKey = QByteArray::fromHex(lorawanKeyHex).toBase64();
    const QString file = home() + QStringLiteral("/config.json");
    ASSERT_TRUE(writeBytes(
        file, R"({"lorawan":{"deveui":")" + QByteArray::fromHex("0102030405060708").toBase64() +
                  R"(","appkey":")" + appKey + R"("},"application":{"intervalReport":900}})"));
    const RunResult batch =
        hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("batch"),
              QStringLiteral("change"), QStringLiteral("--from"), file, QStringLiteral("--count"),
              QStringLiteral("1"), QStringLiteral("--yes")});
    ASSERT_EQ(batch.exitCode, 0) << batch.err << batch.out;
    EXPECT_NE(batch.err.find("Not taken over, they belong to one STICKER: lorawan.radio_deveui, "
                             "lorawan.radio_appkey"),
              std::string::npos)
        << batch.err;
    EXPECT_EQ(data(batch).value(QStringLiteral("unchanged")).toInt(), 1) << batch.out;
}

TEST_F(StickerDbCli, ConfigSetTakesLoRaWANKeysOnlyFromAFile) {
    importKeys();
    const RunResult refused =
        hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
              QStringLiteral("set"),
              QStringLiteral("lorawan.lrw_nwkkey=") + QString::fromLatin1(otherSecretHex)});
    EXPECT_EQ(refused.exitCode, 2) << refused.out;
    EXPECT_EQ(errorCode(refused), QStringLiteral("usage.invalid_argument"));
    EXPECT_TRUE(errorMessage(refused).contains(QStringLiteral("--from FILE"))) << refused.out;
    // DevEUI is not a key: as KEY=VALUE it is accepted for one STICKER.
    const RunResult deveui =
        hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
              QStringLiteral("set"), QStringLiteral("lorawan.radio_deveui=0011223344556678")});
    EXPECT_EQ(deveui.exitCode, 0) << deveui.err << deveui.out;
    // From a file the key is accepted (as before ADR-0469).
    const QString file = home() + QStringLiteral("/keys.json");
    ASSERT_TRUE(writeBytes(file, R"({"lorawan":{"nwkkey":")" +
                                     QByteArray::fromHex(otherSecretHex).toBase64() + R"("}})"));
    const RunResult fromFile =
        hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
              QStringLiteral("set"), QStringLiteral("--from"), file});
    EXPECT_EQ(fromFile.exitCode, 0) << fromFile.err << fromFile.out;
    EXPECT_EQ(data(fromFile).value(QStringLiteral("changed")).toInt(), 1) << fromFile.out;
}

// ---- ADR-0470: `config get` hides the LoRaWAN keys unless asked ---------------------------------

TEST_F(StickerDbCli, ConfigGetHidesTheLoRaWANKeys) {
    importKeys();
    // hwio() checks stdout and stderr for every spelling of the keys.
    const RunResult human =
        hwio({QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("get"),
              QStringLiteral("--section"), QStringLiteral("lorawan")});
    ASSERT_EQ(human.exitCode, 0) << human.err << human.out;
    for (const char* key : {"lorawan.lrw_nwkkey", "lorawan.radio_appkey"}) {
        const std::size_t row = human.out.find(key);
        ASSERT_NE(row, std::string::npos) << key << human.out;
        const std::string line = human.out.substr(row, human.out.find('\n', row) - row);
        EXPECT_NE(line.find("<redacted>"), std::string::npos) << line;
    }
    EXPECT_NE(human.err.find("The LoRaWAN keys are hidden. Show them with --with-keys or write "
                             "them to a file with --out FILE."),
              std::string::npos)
        << human.err;
    const RunResult json = hwio({QStringLiteral("--json"), QStringLiteral("sticker"),
                                 QStringLiteral("config"), QStringLiteral("get")});
    ASSERT_EQ(json.exitCode, 0) << json.err << json.out;
    const QJsonObject lorawan = data(json).value(QStringLiteral("lorawan")).toObject();
    EXPECT_EQ(lorawan.value(QStringLiteral("lrw_nwkkey")).toString(), QStringLiteral("<redacted>"));
    EXPECT_EQ(lorawan.value(QStringLiteral("radio_appkey")).toString(),
              QStringLiteral("<redacted>"));
    EXPECT_EQ(lorawan.value(QStringLiteral("radio_deveui")).toString().size(), 16); // not a key
    EXPECT_NE(json.err.find("--with-keys"), std::string::npos) << json.err;
    // No key in the section asked for: nothing hidden, nothing said.
    const RunResult application =
        hwio({QStringLiteral("sticker"), QStringLiteral("config"), QStringLiteral("get"),
              QStringLiteral("--section"), QStringLiteral("application")});
    ASSERT_EQ(application.exitCode, 0) << application.err;
    EXPECT_EQ(application.err.find("hidden"), std::string::npos) << application.err;
}

TEST_F(StickerDbCli, ConfigGetWithKeysShowsThem) {
    importKeys();
    // Not hwio(): the keys are asked for. TearDown still checks every log file for them.
    const RunResult human = run({QStringLiteral("sticker"), QStringLiteral("config"),
                                 QStringLiteral("get"), QStringLiteral("--with-keys")},
                                scenarioEnvironment("sticker.json"));
    ASSERT_EQ(human.exitCode, 0) << human.err << human.out;
    EXPECT_NE(human.out.find(lorawanKeyHex), std::string::npos) << human.out;
    EXPECT_EQ(human.out.find("<redacted>"), std::string::npos) << human.out;
    expectNoKeys(human.err, "stderr");
    EXPECT_EQ(human.err.find("hidden"), std::string::npos) << human.err;
    const RunResult json =
        run({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
             QStringLiteral("get"), QStringLiteral("--with-keys")},
            scenarioEnvironment("sticker.json"));
    ASSERT_EQ(json.exitCode, 0) << json.err << json.out;
    const QJsonObject lorawan = data(json).value(QStringLiteral("lorawan")).toObject();
    EXPECT_EQ(lorawan.value(QStringLiteral("lrw_nwkkey")).toString(),
              QString::fromLatin1(lorawanKeyHex));
    EXPECT_EQ(lorawan.value(QStringLiteral("radio_appkey")).toString(),
              QString::fromLatin1(lorawanKeyHex));
    expectNoKeys(json.err, "stderr");
}

TEST_F(StickerDbCli, ConfigGetOutWritesTheKeysToTheFileOnly) {
    importKeys();
    const QString json = home() + QStringLiteral("/config.json");
    const QString csv = home() + QStringLiteral("/config.csv");
    // hwio(): standard output and stderr (and the --json envelope) stay without the keys.
    const RunResult toJson =
        hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
              QStringLiteral("get"), QStringLiteral("--out"), json});
    ASSERT_EQ(toJson.exitCode, 0) << toJson.err << toJson.out;
    EXPECT_EQ(data(toJson).value(QStringLiteral("file")).toString(), json);
    EXPECT_EQ(data(toJson)
                  .value(QStringLiteral("lorawan"))
                  .toObject()
                  .value(QStringLiteral("lrw_nwkkey"))
                  .toString(),
              QStringLiteral("<redacted>"));
    EXPECT_TRUE(readBytes(json).contains(QByteArray::fromHex(lorawanKeyHex).toBase64()));
    const RunResult toCsv = hwio({QStringLiteral("sticker"), QStringLiteral("config"),
                                  QStringLiteral("get"), QStringLiteral("--out"), csv});
    ASSERT_EQ(toCsv.exitCode, 0) << toCsv.err << toCsv.out;
    EXPECT_EQ(toCsv.out, "Written to " + csv.toStdString() + ".\n");
    EXPECT_TRUE(readBytes(csv).contains(QByteArray(lorawanKeyHex).toUpper()));
    // The file is applied again as it is, keys included.
    for (const QString& file : {json, csv}) {
        const RunResult applied =
            hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
                  QStringLiteral("set"), QStringLiteral("--from"), file});
        EXPECT_EQ(applied.exitCode, 0) << file.toStdString() << applied.err << applied.out;
    }
}

TEST_F(StickerDbCli, ConfigSetRefusesTheHiddenKeyMarker) {
    importKeys();
    // KEY=VALUE: a key is refused by its name already (ADR-0469).
    const RunResult argument =
        hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
              QStringLiteral("set"), QStringLiteral("lorawan.lrw_nwkkey=<redacted>")});
    EXPECT_EQ(argument.exitCode, 2) << argument.out;
    EXPECT_EQ(errorCode(argument), QStringLiteral("usage.invalid_argument"));
    // From a file (proto3 JSON, the Manager's CSV, the output of `config get` saved as a file).
    const QString json = home() + QStringLiteral("/hidden.json");
    ASSERT_TRUE(writeBytes(json, R"({"lorawan":{"appkey":"<redacted>"}})"));
    const QString csv = home() + QStringLiteral("/hidden.csv");
    ASSERT_TRUE(writeBytes(csv, "serial,lorawan.nwkkey\r\n2162190413,<redacted>\r\n"));
    for (const QString& file : {json, csv}) {
        const RunResult refused =
            hwio({QStringLiteral("--json"), QStringLiteral("sticker"), QStringLiteral("config"),
                  QStringLiteral("set"), QStringLiteral("--from"), file});
        EXPECT_EQ(refused.exitCode, 2) << file.toStdString() << refused.out;
        EXPECT_EQ(errorCode(refused), QStringLiteral("usage.invalid_argument"));
        EXPECT_TRUE(errorMessage(refused).contains(QStringLiteral("hidden LoRaWAN key")))
            << refused.out;
    }
}

} // namespace
