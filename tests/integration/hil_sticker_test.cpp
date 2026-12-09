// Hardware-in-the-loop tests of STICKER over NFC (plan 0041 step 17). Skipped unless HWIO_HIL=1 and
// a reader with a STICKER on FW 2.0 is present. Environment:
//   HWIO_HIL=1                         run them
//   HWIO_HIL_NFC_READER=SUBSTRING      the reader (default: the only reader with a tag)
//   HWIO_HIL_STICKER_KEYS=FILE         the key CSV with the STICKER's secret key (the encrypted
//                                      tests are skipped without it). Plan 0068: it is imported
//                                      into a temporary database of saved STICKERs (fake keychain,
//                                      never the user's database or keychain), whose provider the
//                                      tests use; set-key exports that database with its keys back
//                                      to FILE after the stage and after the commit, so the bench
//                                      file always has the valid key
//   HWIO_HIL_DESTRUCTIVE=1             also run save + restart and the set-key round trip
// The STICKER must lie still on the reader for the whole run.

#include "fake/fake_keychain.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/device/nfc_backend.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "hwio/sticker/sticker_client.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/database_key_provider.h"
#include "hwio/stickerdb/sticker_database.h"

#include <QFile>
#include <QIODevice>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;
namespace proto = hwio::sticker::proto;

bool hilEnabled() { return qEnvironmentVariable("HWIO_HIL") == QStringLiteral("1"); }
bool destructive() { return qEnvironmentVariable("HWIO_HIL_DESTRUCTIVE") == QStringLiteral("1"); }

class HilSticker : public ::testing::Test {
protected:
    void SetUp() override {
        if (!hilEnabled()) {
            GTEST_SKIP() << "hardware-in-the-loop test; set HWIO_HIL=1 to run it";
        }
        auto api = hwio::device::createPcscApi();
        ASSERT_TRUE(api) << api.error().detail;
        m_api = *api;
        auto readers = hwio::hw::pcsc::enumerateReaders(*m_api);
        ASSERT_TRUE(readers) << readers.error().detail;
        const std::string wanted = qEnvironmentVariable("HWIO_HIL_NFC_READER").toStdString();
        for (const auto& reader : *readers) {
            if (wanted.empty() ? reader.tagPresent
                               : reader.name.find(wanted) != std::string::npos) {
                m_reader = reader.name;
            }
        }
        if (m_reader.empty()) {
            GTEST_SKIP() << "no NFC reader with a tag";
        }
        auto session = hwio::device::StickerSession::create(
            m_registry, hwio::device::StickerSession::Options{.api = m_api,
                                                              .reader = m_reader,
                                                              .profile = nullptr,
                                                              .tagWait = 5s,
                                                              .expectedSerial = std::nullopt,
                                                              .onStateChanged = {}});
        ASSERT_TRUE(session) << session.error().detail;
        m_session = std::move(*session);
        auto basic = m_session->open().get();
        ASSERT_TRUE(basic) << basic.error().message << " " << basic.error().detail;
        m_basic = *basic;
        const QString keys = qEnvironmentVariable("HWIO_HIL_STICKER_KEYS");
        if (!keys.isEmpty()) {
            m_keyFile = std::filesystem::path(keys.toStdU16String());
            importKeyFile();
            if (m_keys) {
                m_device = m_keys->find(m_basic.serialNumber);
            }
        }
    }

    // Plan 0068 (ADR-0468): the key CSV goes into a temporary database (fake keychain reporting
    // none: the master key is a file in the temporary folder).
    void importKeyFile() {
        ASSERT_TRUE(m_dbDir.isValid());
        auto store = std::make_shared<hwio::stickerdb::FakeKeychainStore>();
        store->setAvailable(false);
        hwio::stickerdb::StickerDatabase::Options options;
        options.directory = std::filesystem::path(m_dbDir.path().toStdU16String());
        options.keychain = std::make_unique<hwio::stickerdb::FakeKeychain>(std::move(store));
        auto db = hwio::stickerdb::StickerDatabase::open(std::move(options));
        ASSERT_TRUE(db) << db.error().detail;
        m_db = std::move(*db);
        QFile file(QString::fromStdU16String(m_keyFile.u16string()));
        ASSERT_TRUE(file.open(QIODevice::ReadOnly)) << m_keyFile.string();
        auto plan = m_db->planImport(file.readAll().toStdString()).get();
        ASSERT_TRUE(plan) << plan.error().detail;
        auto applied =
            m_db->applyImport(*plan, hwio::stickerdb::KeyConflictChoice::UseFileKeys).get();
        ASSERT_TRUE(applied) << applied.error().detail;
        m_keys.emplace(*m_db);
    }

    // The database with its keys back to the bench's key file (the valid key is never lost).
    void exportKeyFile() {
        hwio::stickerdb::ExportOptions options;
        options.withKeys = true;
        options.vendorKeys = true;
        auto exported = m_db->exportCsv(m_keyFile, options).get();
        ASSERT_TRUE(exported) << exported.error().detail;
    }

    void needKey() {
        if (!m_device || !m_device->secretKey) {
            GTEST_SKIP() << "no secret key for STICKER " << m_basic.serialNumber
                         << " (HWIO_HIL_STICKER_KEYS)";
        }
    }

    template <class T>
    hwio::Result<T> run(const std::function<hwio::Result<T>(hwio::sticker::StickerClient&)>& op) {
        const std::optional<hwio::sticker::DeviceKeys>* device = &m_device;
        return m_session
            ->run<T>("hil",
                     [device, op](hwio::sticker::StickerClient& client) -> hwio::Result<T> {
                         if (*device && (*device)->secretKey) {
                             client.setOwnerKey((*device)->secretKey->clone());
                             if ((*device)->previousSecretKey) {
                                 client.setPreviousOwnerKey((*device)->previousSecretKey->clone());
                             }
                         }
                         return op(client);
                     })
            .get();
    }

    [[nodiscard]] const proto::BasicInfo& basic() const { return m_basic; }
    hwio::device::StickerSession& session() { return *m_session; }
    // The database of the key file (HWIO_HIL_STICKER_KEYS), nullptr without one; needKey()
    // implies one.
    hwio::stickerdb::DatabaseKeyProvider* keys() { return m_keys ? &*m_keys : nullptr; }
    [[nodiscard]] const std::filesystem::path& keyFile() const { return m_keyFile; }

private:
    hwio::device::SessionRegistry m_registry;
    std::shared_ptr<hwio::hw::pcsc::IPcscApi> m_api;
    std::string m_reader;
    std::unique_ptr<hwio::device::StickerSession> m_session;
    proto::BasicInfo m_basic;
    QTemporaryDir m_dbDir;
    std::filesystem::path m_keyFile;
    std::unique_ptr<hwio::stickerdb::StickerDatabase> m_db;
    std::optional<hwio::stickerdb::DatabaseKeyProvider> m_keys; // over m_db
    std::optional<hwio::sticker::DeviceKeys> m_device;
};

TEST_F(HilSticker, BasicInfo) {
    EXPECT_EQ(basic().configVersion, 4U);
    EXPECT_EQ(basic().fwMajor, 2U);
    EXPECT_NE(basic().serialNumber, 0U);
    // Several plain exchanges in one hold (the transient 01 0F tag errors are retried).
    for (int i = 0; i < 10; ++i) {
        auto again = run<proto::BasicInfo>([](auto& c) { return c.basicInfo(); });
        ASSERT_TRUE(again) << again.error().detail;
        EXPECT_EQ(again->serialNumber, basic().serialNumber);
    }
}

TEST_F(HilSticker, RepeatedFieldCyclesKeepTheTag) {
    // Plan 0041 risk 2: field cycles must not lose the tag (or it is re-detected within 3 s).
    for (int i = 0; i < 5; ++i) {
        auto cycled = run<proto::BasicInfo>(
            [](hwio::sticker::StickerClient& c) -> hwio::Result<proto::BasicInfo> {
                auto restart = c.session().awaitRestart(); // cycles the field and bootstraps
                if (!restart) {
                    return std::unexpected(restart.error());
                }
                return *restart;
            });
        ASSERT_TRUE(cycled) << i << ": " << cycled.error().detail;
    }
}

TEST_F(HilSticker, WrongKeyIsRejected) {
    auto result = session()
                      .run<proto::Info>("hil",
                                        [](hwio::sticker::StickerClient& client) {
                                            client.setOwnerKey(*hwio::crypto::SecretKey::fromHex(
                                                "ffeeddccbbaa99887766554433221100"));
                                            return client.info();
                                        })
                      .get();
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, hwio::ErrorCode::StickerRejected) << result.error().detail;
}

TEST_F(HilSticker, InfoConfigRadioHistoryW1) {
    needKey();
    auto info = run<proto::Info>([](auto& c) { return c.info(); });
    ASSERT_TRUE(info) << info.error().detail;
    EXPECT_EQ(info->serialNumber.value_or(0), basic().serialNumber);
    auto config = run<proto::ConfigValues>([](auto& c) { return c.config(); });
    ASSERT_TRUE(config) << config.error().detail;
    EXPECT_GT(config->fieldCount(), 10U);
    auto radio = run<proto::RadioState>([](auto& c) { return c.radioState(); });
    ASSERT_TRUE(radio) << radio.error().detail;
    auto history = run<std::vector<proto::HistoryFrame>>([](auto& c) { return c.history({}, 2); });
    ASSERT_TRUE(history) << history.error().detail;
    auto w1 = run<std::vector<proto::Bytes>>([](auto& c) { return c.w1Scan(); });
    // A unit without a 1-Wire bus answers NOT_READY "1-wire bus".
    EXPECT_TRUE(w1 || w1.error().code == hwio::ErrorCode::StickerDeviceError) << w1.error().detail;
}

TEST_F(HilSticker, SetANonPersistentValueAndReadItBack) {
    needKey();
    auto before = run<proto::ConfigValues>([](auto& c) { return c.config(); });
    ASSERT_TRUE(before) << before.error().detail;
    const proto::FieldValue* report = before->find(proto::ConfigGroup::Application, 3);
    ASSERT_NE(report, nullptr);
    const std::uint32_t original = std::get<std::uint32_t>(*report);
    const std::uint32_t changed = original == 900 ? 960 : 900;
    proto::ConfigValues change;
    change.set(proto::ConfigGroup::Application, 3, changed);
    auto set = run<hwio::sticker::SetParamResult>(
        [&change](auto& c) { return c.setParam(change, false); });
    ASSERT_TRUE(set) << set.error().detail;
    auto after = run<proto::ConfigValues>([](auto& c) { return c.config(); });
    ASSERT_TRUE(after) << after.error().detail;
    EXPECT_EQ(std::get<std::uint32_t>(*after->find(proto::ConfigGroup::Application, 3)), changed);
    // Back to the original value (still not saved: a restart drops the staged change anyway).
    proto::ConfigValues restore;
    restore.set(proto::ConfigGroup::Application, 3, original);
    ASSERT_TRUE(run<hwio::sticker::SetParamResult>(
        [&restore](auto& c) { return c.setParam(restore, false); }));
}

TEST_F(HilSticker, SaveAndRestartWindow) {
    needKey();
    if (!destructive()) {
        GTEST_SKIP() << "restarts the STICKER; set HWIO_HIL_DESTRUCTIVE=1";
    }
    const auto started = std::chrono::steady_clock::now();
    auto restart = run<hwio::sticker::RestartResult>([](auto& c) { return c.settingsSave(); });
    ASSERT_TRUE(restart) << restart.error().detail;
    EXPECT_TRUE(restart->backOnline) << (restart->waitError ? restart->waitError->detail : "");
    std::cout << "back after "
              << std::chrono::duration_cast<std::chrono::milliseconds>(
                     std::chrono::steady_clock::now() - started)
                     .count()
              << " ms\n";
}

TEST_F(HilSticker, SetKeyRoundTrip) {
    needKey();
    if (!destructive()) {
        GTEST_SKIP() << "changes the secret key (key file updated); set HWIO_HIL_DESTRUCTIVE=1";
    }
    const hwio::crypto::SecretKey next = hwio::crypto::SecretKey::random();
    ASSERT_NE(keys(), nullptr);
    ASSERT_TRUE(keys()->stageNewSecret(basic().serialNumber, next));
    exportKeyFile(); // both keys in the bench file before anything is sent
    auto restart =
        run<hwio::sticker::RestartResult>([&next](auto& c) { return c.setSecretKey(next); });
    ASSERT_TRUE(restart) << restart.error().detail;
    ASSERT_TRUE(restart->backOnline);
    auto confirmed =
        run<proto::Info>([](auto& c) { return c.info(); }); // the client uses `next` now
    ASSERT_TRUE(confirmed) << confirmed.error().detail;
    ASSERT_TRUE(keys()->commitNewSecret(basic().serialNumber));
    exportKeyFile();
    const hwio::sticker::DeviceKeys saved =
        keys()->find(basic().serialNumber).value_or(hwio::sticker::DeviceKeys{});
    EXPECT_TRUE(saved.secretKey && saved.secretKey->equals(next));
    EXPECT_FALSE(saved.previousSecretKey.has_value());
    auto reloaded = hwio::sticker::KeyStore::load(keyFile());
    ASSERT_TRUE(reloaded);
    auto row = reloaded->find(basic().serialNumber);
    ASSERT_TRUE(row.has_value());
    const hwio::sticker::DeviceKeys stored = std::move(row).value_or(hwio::sticker::DeviceKeys{});
    EXPECT_TRUE(stored.secretKey.has_value() && stored.secretKey->equals(next));
    EXPECT_FALSE(stored.previousSecretKey.has_value());
}

} // namespace
