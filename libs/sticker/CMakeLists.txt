# libs/sticker - STICKER over NFC (plan/features/0041-sticker-nfc-backend-cli.md, ADR-0340..0346,
# ADR-0350): the ST25DV mailbox driver, channel framing and the AES-CCM envelope with counter
# bookkeeping, the hand protobuf codec of app_config.proto v2.0.0 (ADR-0343), the mailbox session
# and the typed client of all NFC commands, the key CSV store (ADR-0344) and the Manager-compatible
# file formats (ADR-0350). UI-independent; talks to readers only through hw::pcsc::ITagLink.
# Backend library: QtCore only (ADR-0004), static (ADR-0022).

hwio_add_backend_library(hwio_sticker
    include/hwio/sticker/clock.h
    include/hwio/sticker/config_schema.h
    include/hwio/sticker/mailbox_session.h
    include/hwio/sticker/proto/messages.h
    include/hwio/sticker/proto/wire.h
    include/hwio/sticker/st25dv_mailbox.h
    include/hwio/sticker/sticker_client.h
    include/hwio/sticker/wire_codec.h
    src/clock.cpp
    src/config_schema.cpp
    src/mailbox_session.cpp
    src/proto/messages.cpp
    src/proto/wire.cpp
    src/st25dv_mailbox.cpp
    src/sticker_client.cpp
    src/wire_codec.cpp)
# Plan 0041 steps 7-8: key CSV store and file formats.
target_sources(hwio_sticker PRIVATE
    # KEYSTORE-FORMATS-SOURCES (begin)
    include/hwio/sticker/formats/alarm_rules.h
    include/hwio/sticker/formats/config_file.h
    include/hwio/sticker/formats/config_json.h
    include/hwio/sticker/formats/config_migration.h
    include/hwio/sticker/formats/csv.h
    include/hwio/sticker/formats/history.h
    include/hwio/sticker/formats/lrw_keys.h
    include/hwio/sticker/formats/saved_stickers.h
    include/hwio/sticker/formats/template.h
    include/hwio/sticker/key_provider.h
    include/hwio/sticker/key_store.h
    src/formats/alarm_rules.cpp
    src/formats/config_file.cpp
    src/formats/config_json.cpp
    src/formats/config_migration.cpp
    src/formats/csv.cpp
    src/formats/format_util.cpp
    src/formats/format_util.h
    src/formats/history.cpp
    src/formats/lrw_keys.cpp
    src/formats/saved_stickers.cpp
    src/formats/template.cpp
    src/key_store.cpp
    # KEYSTORE-FORMATS-SOURCES (end)
    )
add_library(hwio::sticker ALIAS hwio_sticker)
target_compile_definitions(hwio_sticker PRIVATE ${HWIO_TEST_OVERRIDES_DEFINE})
target_include_directories(hwio_sticker PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hwio_sticker PUBLIC hwio::core hwio::crypto hwio::hw_pcsc Qt6::Core)

# ADR-0341, ADR-0127: the simulated ST25DV + STICKER firmware (port of the Manager's FakeSt25dv),
# for tests and the scenario backend of builds with HWIO_TEST_OVERRIDES. Never in a build without.
if(HWIO_BUILD_TESTS OR HWIO_TEST_OVERRIDES)
    hwio_add_backend_library(hwio_sticker_fake
        src/fake/fake_st25dv.cpp
        src/fake/fake_st25dv.h)
    add_library(hwio::sticker_fake ALIAS hwio_sticker_fake)
    target_include_directories(hwio_sticker_fake PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(hwio_sticker_fake PUBLIC hwio::sticker hwio::hw_pcsc_fake)
endif()

if(HWIO_BUILD_TESTS)
    add_subdirectory(tests)
endif()
