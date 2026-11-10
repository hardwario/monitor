#pragma once

// The PC/SC backend of the application (plan 0041 step 10, ADR-0341): the runtime-loaded OS
// library, or - in builds with HWIO_TEST_OVERRIDES only (ADR-0087, ADR-0127) - the simulated
// readers and STICKERs of the JSON scenario named by $HWIO_FAKE_NFC_SCENARIO
// (tests/nfc_scenarios/*.json).

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"

#include <memory>

namespace hwio::device {

// Errors: dependency.pcsc_not_found (the OS library), usage.invalid_argument (a bad scenario).
[[nodiscard]] Result<std::shared_ptr<hw::pcsc::IPcscApi>> createPcscApi();

} // namespace hwio::device
