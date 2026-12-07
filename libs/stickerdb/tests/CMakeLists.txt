# Unit tests of libs/stickerdb (plan 0068 steps B2, B3, B4, B5 and the key API). Every test uses a
# temporary folder and FakeKeychain: this target never links hwio_stickerdb_keychain (the
# QtKeychain adapter), so the OS keychain cannot be reached from it (D18). Needs the system
# libcrypto 3 and the Qt SQLite driver.

# A second process for the two-process and the crash-between-stage-and-commit tests.
add_executable(hwio_stickerdb_test_child child.cpp)
hwio_apply_target_defaults(hwio_stickerdb_test_child)
target_link_libraries(hwio_stickerdb_test_child PRIVATE hwio::stickerdb)

add_executable(hwio_stickerdb_tests
    csv_test.cpp
    database_test.cpp
    key_provider_test.cpp
    keys_test.cpp
    main.cpp
    test_support.h)
hwio_apply_target_defaults(hwio_stickerdb_tests)
target_link_libraries(hwio_stickerdb_tests PRIVATE hwio::stickerdb hwio::stickerdb_fake Qt6::Sql
                                                   GTest::gmock)
target_compile_definitions(hwio_stickerdb_tests PRIVATE
    "HWIO_STICKERDB_CHILD=\"$<TARGET_FILE:hwio_stickerdb_test_child>\"")
add_dependencies(hwio_stickerdb_tests hwio_stickerdb_test_child)

gtest_discover_tests(hwio_stickerdb_tests
    DISCOVERY_TIMEOUT 60
    PROPERTIES LABELS "unit")

# D18 ("a test asserts the real paths are not opened"): the guards of appDatabaseOptions() and
# createSystemKeychain() in a test run. The only test binary that links hwio_stickerdb_app (and
# with it the QtKeychain adapter); it never calls an Opener of the user's database.
add_executable(hwio_stickerdb_app_tests app_database_test.cpp main.cpp)
hwio_apply_target_defaults(hwio_stickerdb_app_tests)
target_compile_definitions(hwio_stickerdb_app_tests PRIVATE ${HWIO_TEST_OVERRIDES_DEFINE})
target_link_libraries(hwio_stickerdb_app_tests PRIVATE hwio::stickerdb_app GTest::gmock)
gtest_discover_tests(hwio_stickerdb_app_tests
    DISCOVERY_TIMEOUT 60
    PROPERTIES LABELS "unit")

# D18: the other test binaries must not contain the QtKeychain adapter (checked at configure time).
foreach(_hwio_target IN ITEMS hwio_stickerdb_tests hwio_stickerdb_test_child)
    get_target_property(_hwio_links ${_hwio_target} LINK_LIBRARIES)
    if("hwio::stickerdb_keychain" IN_LIST _hwio_links OR "hwio_stickerdb_keychain" IN_LIST _hwio_links
       OR "qt6keychain" IN_LIST _hwio_links)
        message(FATAL_ERROR "${_hwio_target} must not link the OS keychain adapter (plan 0068 D18).")
    endif()
endforeach()
unset(_hwio_target)
unset(_hwio_links)
