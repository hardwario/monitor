# Unit tests of libs/crypto (plan 0041 step 3): the golden vectors of the firmware
# (tests/nfc_crypto) and of the Manager app (docs/mailbox.md §4.4), tamper and wrong-key cases,
# SecretKey parsing and zeroising; AES-256-GCM vectors, tamper / wrong-AAD cases and Aes256Key
# (plan 0068 B1). Needs the system libcrypto 3 (Linux CI images have it).

add_executable(hwio_crypto_tests
    aes_ccm_test.cpp
    aes_gcm_test.cpp
    main.cpp
    secret_key_test.cpp)
hwio_apply_target_defaults(hwio_crypto_tests)
target_link_libraries(hwio_crypto_tests PRIVATE hwio::crypto GTest::gmock)

gtest_discover_tests(hwio_crypto_tests
    DISCOVERY_TIMEOUT 60
    PROPERTIES LABELS "unit")
