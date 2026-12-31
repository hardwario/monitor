# Soak tests (plan/features/0082, phase B): the fake J-Link and the fake Bluetooth backend for a
# long time. Opt-in like the hil tests: every test is skipped unless HWIO_SOAK_MINUTES is set, and
# where the operating system has no /proc (they are measured on Linux only). Environment:
#   HWIO_SOAK_MINUTES=60   how long each test runs (at least 2: the history has to fill up first)
# The memory check needs a build without sanitizers. nightly.yml uses an optimised one:
#   cmake --preset linux-release -DHWIO_TEST_OVERRIDES=ON -DHWIO_ALLOW_TEST_OVERRIDES_IN_RELEASE=ON
#   cmake --build --preset linux-release --target hwio_soak_tests
#   HWIO_SOAK_MINUTES=2 ctest --preset linux-release -L soak --parallel 3

add_executable(hwio_soak_tests
    main.cpp
    process_usage.cpp
    process_usage.h
    soak_fixture.h
    soak_test.cpp)
# The fake BLE backend exists only with HWIO_TEST_OVERRIDES (ADR-0127).
if(HWIO_TEST_OVERRIDES)
    target_sources(hwio_soak_tests PRIVATE ble_soak_test.cpp)
    target_include_directories(hwio_soak_tests PRIVATE "${PROJECT_SOURCE_DIR}/libs/hw/ble/src")
endif()
hwio_apply_target_defaults(hwio_soak_tests)
target_include_directories(hwio_soak_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    # session_test_support.h (waitFor)
    "${PROJECT_SOURCE_DIR}/libs/device/tests")
target_link_libraries(hwio_soak_tests PRIVATE hwio::device hwio::core_test_support GTest::gmock)
target_compile_definitions(hwio_soak_tests PRIVATE
    "HWIO_FAKE_JLINK_LIBRARY=\"$<TARGET_FILE:hwio_fake_jlink>\""
    "HWIO_BLE_SCENARIOS_DIR=\"${PROJECT_SOURCE_DIR}/tests/ble_scenarios\"")
add_dependencies(hwio_soak_tests hwio_fake_jlink)

gtest_discover_tests(hwio_soak_tests
    DISCOVERY_TIMEOUT 60
    PROPERTIES LABELS "soak" TIMEOUT 5400)
