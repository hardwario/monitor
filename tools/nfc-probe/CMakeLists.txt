# tools/nfc-probe - diagnostic tool for NFC readers and STICKERs (plan 0041 step 1). Built with the
# tests only; never installed or packaged.
add_executable(nfc-probe nfc_probe.cpp)
hwio_apply_target_defaults(nfc-probe)
target_link_libraries(nfc-probe PRIVATE hwio::hw_pcsc hwio::sticker Qt6::Core)
