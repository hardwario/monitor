# libs/hw/pcsc - runtime-loaded PC/SC: reader enumeration and tag presence, ISO 15693 transparent
# exchange, RF-field cycle, per-reader worker thread (plan/features/0041-sticker-nfc-backend-cli.md,
# ADR-0341). Backend library: QtCore only (ADR-0004), static (ADR-0022). The only module that calls
# the OS PC/SC library (CLAUDE.md: vendor APIs only inside libs/hw/* adapters).

hwio_add_backend_library(hwio_hw_pcsc
    include/hwio/hw/pcsc/iso15693_link.h
    include/hwio/hw/pcsc/pcsc_api.h
    include/hwio/hw/pcsc/pcsc_library.h
    include/hwio/hw/pcsc/reader_monitor.h
    include/hwio/hw/pcsc/reader_quirks.h
    include/hwio/hw/pcsc/reader_worker.h
    include/hwio/hw/pcsc/tag_link.h
    include/hwio/hw/pcsc/types.h
    src/iso15693_link.cpp
    src/pcsc_abi.h
    src/pcsc_library.cpp
    src/reader_monitor.cpp
    src/reader_quirks.cpp
    src/reader_worker.cpp
    src/stop_wait.h
    src/types.cpp)
add_library(hwio::hw_pcsc ALIAS hwio_hw_pcsc)
target_compile_definitions(hwio_hw_pcsc PRIVATE ${HWIO_TEST_OVERRIDES_DEFINE})
target_include_directories(hwio_hw_pcsc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hwio_hw_pcsc PUBLIC hwio::core Qt6::Core)

# ADR-0341, ADR-0127: the simulated PC/SC service, for tests and for builds with HWIO_TEST_OVERRIDES
# (the scenario backend, $HWIO_FAKE_NFC_SCENARIO). Never linked into a build without them.
if(HWIO_BUILD_TESTS OR HWIO_TEST_OVERRIDES)
    hwio_add_backend_library(hwio_hw_pcsc_fake
        include/hwio/hw/pcsc/fake_pcsc_api.h
        src/fake/fake_pcsc_api.cpp)
    add_library(hwio::hw_pcsc_fake ALIAS hwio_hw_pcsc_fake)
    target_link_libraries(hwio_hw_pcsc_fake PUBLIC hwio::hw_pcsc)
endif()

if(HWIO_BUILD_TESTS)
    add_subdirectory(tests)
endif()
