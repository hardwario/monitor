// Plan 0068 "Tests and verification" (D18, ADR-0468): a test run never opens the user's database
// of saved STICKERs or the OS keychain. This is the one test binary that links hwio_stickerdb_app
// (and with it the QtKeychain adapter), only to check the guards that keep every other test away
// from them; it never calls an Opener that could reach the user's folder.

#include "hwio/core/error.h"
#include "hwio/stickerdb/app_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/system_keychain.h"

#include <QStandardPaths>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

namespace hwio::stickerdb {
namespace {

// The environment of a test run that sets none of the test variables.
class AppDatabaseTest : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(QStandardPaths::isTestModeEnabled());
        qunsetenv("HWIO_STICKER_TEST_DB");
        qunsetenv("HWIO_STICKER_TEST_KEYS");
    }
};

TEST_F(AppDatabaseTest, TheSystemKeychainIsRefusedInATestRun) {
    auto keychain = createSystemKeychain();
    ASSERT_FALSE(keychain);
    EXPECT_EQ(keychain.error().code, ErrorCode::InternalUnexpected);
}

#ifdef HWIO_TEST_OVERRIDES
TEST_F(AppDatabaseTest, ATestRunWithoutTheTestVariablesHasNoDatabase) {
    // Null Opener: every database request is stickerdb.unavailable; the user's folder is never
    // opened.
    const StickerDatabaseHost::Options options = appDatabaseOptions();
    EXPECT_FALSE(static_cast<bool>(options.open));
    EXPECT_TRUE(options.testKeyFile.empty());
}

TEST_F(AppDatabaseTest, ATestKeyFileAloneGivesNoDatabaseEither) {
    qputenv("HWIO_STICKER_TEST_KEYS", "keys.csv");
    const StickerDatabaseHost::Options options = appDatabaseOptions();
    qunsetenv("HWIO_STICKER_TEST_KEYS");
    EXPECT_FALSE(static_cast<bool>(options.open));
    EXPECT_FALSE(options.testKeyFile.empty());
}
#endif

} // namespace
} // namespace hwio::stickerdb
