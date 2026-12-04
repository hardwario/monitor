# libs/crypto - AES-128-CCM over the runtime-loaded OpenSSL 3 libcrypto and the zeroised SecretKey
# (plan/features/0041-sticker-nfc-backend-cli.md, ADR-0342, ADR-0344); AES-256-GCM and the zeroised
# Aes256Key for the database of saved STICKERs (plan 0068, ADR-0464). Backend library: QtCore only
# (ADR-0004), static (ADR-0022). The only module that calls libcrypto.

hwio_add_backend_library(hwio_crypto
    include/hwio/crypto/aes256_key.h
    include/hwio/crypto/aes_ccm.h
    include/hwio/crypto/aes_gcm.h
    include/hwio/crypto/crypto_library.h
    include/hwio/crypto/secret_key.h
    src/aes256_key.cpp
    src/aes_ccm.cpp
    src/aes_gcm.cpp
    src/cipher_context.h
    src/crypto_abi.h
    src/crypto_library.cpp
    src/secret_key.cpp)
add_library(hwio::crypto ALIAS hwio_crypto)
target_compile_definitions(hwio_crypto PRIVATE ${HWIO_TEST_OVERRIDES_DEFINE})
target_include_directories(hwio_crypto PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hwio_crypto PUBLIC hwio::core Qt6::Core)

if(HWIO_BUILD_TESTS)
    add_subdirectory(tests)
endif()
