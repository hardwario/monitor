// A second process for the libs/stickerdb tests (plan 0068 B2 / key API): never the OS keychain;
// it opens the database of the folder given (key source `file`, no IKeychain).
//
//   hwio_stickerdb_test_child writer DIR FIRST COUNT   adds COUNT rows from serial FIRST, exit 0
//   hwio_stickerdb_test_child stage-and-crash DIR SERIAL HEX
//       stages HEX as the new secret key of SERIAL and ends the process at once, without
//       commitNewSecret and without closing the database (a crash between stage and commit)
//   hwio_stickerdb_test_child provider-stage-and-crash DIR SERIAL HEX
//       the same through DatabaseKeyProvider (the IKeyProvider adapter of plan 0068 step B4)

#include "hwio/crypto/secret_key.h"
#include "hwio/stickerdb/database_key_provider.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/types.h"

#include <QCoreApplication>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QtContainerFwd>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>

namespace {

hwio::stickerdb::NewSticker newSticker(std::uint32_t serial) {
    hwio::stickerdb::NewSticker out;
    out.serial = serial;
    return out;
}

int fail(const std::string& what) {
    std::fputs((what + "\n").c_str(), stderr);
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    QStandardPaths::setTestModeEnabled(true);
    const QCoreApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.size() < 3) {
        return fail("usage: writer DIR FIRST COUNT | stage-and-crash DIR SERIAL HEX");
    }
    hwio::stickerdb::StickerDatabase::Options options;
    options.directory = std::filesystem::path(args.at(2).toStdString());
    auto db = hwio::stickerdb::StickerDatabase::open(std::move(options));
    if (!db) {
        return fail("open: " + db.error().detail);
    }
    if (args.at(1) == QStringLiteral("writer") && args.size() == 5) {
        const auto first = args.at(3).toUInt();
        const auto count = args.at(4).toUInt();
        for (std::uint32_t i = 0; i < count; ++i) {
            if (auto added = (*db)->add(newSticker(first + i)).get(); !added) {
                return fail("add: " + added.error().detail);
            }
        }
        return 0;
    }
    if (args.at(1) == QStringLiteral("stage-and-crash") && args.size() == 5) {
        auto key = hwio::crypto::SecretKey::fromHex(args.at(4).toStdString());
        if (!key) {
            return fail("key");
        }
        if (auto staged = (*db)->stageNewSecret(args.at(3).toUInt(), std::move(*key)).get();
            !staged) {
            return fail("stage: " + staged.error().detail);
        }
        std::_Exit(3); // no commit, no close: the process "crashes" here
    }
    if (args.at(1) == QStringLiteral("provider-stage-and-crash") && args.size() == 5) {
        auto key = hwio::crypto::SecretKey::fromHex(args.at(4).toStdString());
        if (!key) {
            return fail("key");
        }
        hwio::stickerdb::DatabaseKeyProvider provider(**db);
        if (auto staged = provider.stageNewSecret(args.at(3).toUInt(), *key); !staged) {
            return fail("stage: " + staged.error().detail);
        }
        std::_Exit(3); // the command would be sent now; the process "crashes" instead
    }
    return fail("unknown mode");
}
