# libs/stickerdb - the database of saved STICKERs (plan/features/0068, ADR-0463..0468): SQLite
# through Qt SQL on one owned thread, schema and forward-only migrations, the change log, the
# master key (IKeychain, key file) and the AES-256-GCM encryption of the stored keys, CSV import
# and export in the Manager's format. Backend library: QtCore + QtSql (ADR-0463 amends ADR-0004),
# static (ADR-0022). The QtKeychain adapter is a separate target (hwio_stickerdb_keychain) that no
# test links.

hwio_add_backend_library(hwio_stickerdb
    include/hwio/stickerdb/csv_transfer.h
    include/hwio/stickerdb/database_key_provider.h
    include/hwio/stickerdb/keychain.h
    include/hwio/stickerdb/sticker_database.h
    include/hwio/stickerdb/sticker_database_host.h
    include/hwio/stickerdb/types.h
    src/change_log.cpp
    src/change_log.h
    src/database_key_provider.cpp
    src/key_vault.cpp
    src/key_vault.h
    src/sql.cpp
    src/sql.h
    src/sticker_database.cpp
    src/sticker_database_host.cpp
    src/text_rules.cpp
    src/text_rules.h
    src/worker.cpp
    src/worker.h
    src/worker_csv.cpp
    src/worker_util.cpp
    src/worker_util.h)
add_library(hwio::stickerdb ALIAS hwio_stickerdb)
target_compile_definitions(hwio_stickerdb PRIVATE ${HWIO_TEST_OVERRIDES_DEFINE})
target_include_directories(hwio_stickerdb PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
# D7, D18 (ADR-0468): the key CSV as the key provider (StickerDatabaseHost::Options::testKeyFile,
# setTestKeyFile) exists only in builds with tests or test overrides - never in a packaged build
# (linux-package, the installers: both OFF). PUBLIC, so every consumer sees the same class layout.
if(HWIO_BUILD_TESTS OR HWIO_TEST_OVERRIDES)
    target_compile_definitions(hwio_stickerdb PUBLIC HWIO_STICKERDB_TEST_KEYS)
endif()
target_link_libraries(hwio_stickerdb
    PUBLIC hwio::core hwio::crypto hwio::sticker Qt6::Core
    PRIVATE Qt6::Sql)

# ADR-0464: the OS keychain through QtKeychain (cmake/HWioDeps.cmake). Only the apps link this
# target (and hwio_stickerdb_app_tests, which checks that it refuses); other tests never do (D18),
# and createSystemKeychain() refuses in QStandardPaths' test mode.
hwio_add_backend_library(hwio_stickerdb_keychain
    include/hwio/stickerdb/system_keychain.h
    src/qt_keychain_adapter.cpp)
add_library(hwio::stickerdb_keychain ALIAS hwio_stickerdb_keychain)
target_link_libraries(hwio_stickerdb_keychain PUBLIC hwio::stickerdb PRIVATE qt6keychain)

# D18, ADR-0468: the in-memory keychain for tests and the test-override builds. Never in a build
# without them.
if(HWIO_BUILD_TESTS OR HWIO_TEST_OVERRIDES)
    hwio_add_backend_library(hwio_stickerdb_fake
        src/fake/fake_keychain.cpp
        src/fake/fake_keychain.h)
    add_library(hwio::stickerdb_fake ALIAS hwio_stickerdb_fake)
    target_include_directories(hwio_stickerdb_fake PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(hwio_stickerdb_fake PUBLIC hwio::stickerdb)
endif()

# Plan 0068 phase C: the database of an application process (app_database.h): <AppData>/stickers
# with the OS keychain; in test-override builds also $HWIO_STICKER_TEST_DB / _KEYS with the fake
# keychain. Only the apps (GUI, CLI) link it, and hwio_stickerdb_app_tests to check that a test
# run gets no database (D18).
hwio_add_backend_library(hwio_stickerdb_app
    include/hwio/stickerdb/app_database.h
    src/app_database.cpp)
add_library(hwio::stickerdb_app ALIAS hwio_stickerdb_app)
target_compile_definitions(hwio_stickerdb_app PRIVATE ${HWIO_TEST_OVERRIDES_DEFINE})
target_link_libraries(hwio_stickerdb_app PUBLIC hwio::stickerdb PRIVATE hwio::stickerdb_keychain)
if(HWIO_TEST_OVERRIDES)
    target_link_libraries(hwio_stickerdb_app PRIVATE hwio::stickerdb_fake)
endif()

if(HWIO_BUILD_TESTS)
    add_subdirectory(tests)
endif()
