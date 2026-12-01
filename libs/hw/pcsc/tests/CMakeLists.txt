# Unit tests of libs/hw/pcsc (GoogleTest + GMock, ADR-0010; plan 0041 step 2): Iso15693Link on a
# GMock IPcscApi with the APDU bytes of the ACR1552 feasibility record, error mapping, quirks, and
# ReaderMonitor / ReaderWorker on the simulated PC/SC service (also under TSan).

add_executable(hwio_hw_pcsc_tests
    iso15693_link_test.cpp
    main.cpp
    mock_pcsc_api.h
    pcsc_library_test.cpp
    reader_threads_test.cpp)
hwio_apply_target_defaults(hwio_hw_pcsc_tests)
target_include_directories(hwio_hw_pcsc_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src")
target_link_libraries(hwio_hw_pcsc_tests PRIVATE hwio::hw_pcsc hwio::hw_pcsc_fake GTest::gmock)

gtest_discover_tests(hwio_hw_pcsc_tests
    DISCOVERY_TIMEOUT 60
    PROPERTIES LABELS "unit")
