# Unit tests of libs/sticker (plan 0041 steps 4-8): codec vectors and the schema check, mailbox and
# session on the fake ST25DV, the typed client, KeyStore and the file formats.

add_executable(hwio_sticker_tests
    mailbox_session_test.cpp
    main.cpp
    proto_test.cpp
    schema_check_test.cpp)
# Plan 0041 steps 7-8 (KeyStore, formats).
target_sources(hwio_sticker_tests PRIVATE
    # KEYSTORE-FORMATS-TESTS (begin)
    alarm_rules_test.cpp
    formats_config_test.cpp
    formats_misc_test.cpp
    key_store_test.cpp
    # KEYSTORE-FORMATS-TESTS (end)
    )
hwio_apply_target_defaults(hwio_sticker_tests)
target_include_directories(hwio_sticker_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src"
    "${PROJECT_SOURCE_DIR}/libs/hw/pcsc/tests")
target_link_libraries(hwio_sticker_tests PRIVATE hwio::sticker hwio::sticker_fake GTest::gmock)
target_compile_definitions(hwio_sticker_tests PRIVATE
    "HWIO_STICKER_SCHEMA_DIR=\"${PROJECT_SOURCE_DIR}/libs/sticker/schema\""
    "HWIO_STICKER_TEST_DATA_DIR=\"${PROJECT_SOURCE_DIR}/tests/data/sticker\"")

gtest_discover_tests(hwio_sticker_tests
    DISCOVERY_TIMEOUT 60
    PROPERTIES LABELS "unit")
