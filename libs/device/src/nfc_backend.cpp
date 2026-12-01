#include "hwio/device/nfc_backend.h"

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/pcsc_library.h"

#include <expected>
#include <memory>
#include <utility>

#ifdef HWIO_TEST_OVERRIDES
#include "fake/fake_st25dv.h"

#include <QString>
#include <QtEnvironmentVariables>

#include <filesystem>
#endif

namespace hwio::device {

Result<std::shared_ptr<hw::pcsc::IPcscApi>> createPcscApi() {
#ifdef HWIO_TEST_OVERRIDES
    // ADR-0087, ADR-0127: only in builds with HWIO_TEST_OVERRIDES.
    const QString scenario = qEnvironmentVariable("HWIO_FAKE_NFC_SCENARIO");
    if (!scenario.isEmpty()) {
        auto fake =
            sticker::fake::loadFakeNfcScenario(std::filesystem::path(scenario.toStdU16String()));
        if (!fake) {
            return std::unexpected(std::move(fake).error());
        }
        return std::shared_ptr<hw::pcsc::IPcscApi>(std::move(*fake));
    }
#endif
    auto library = hw::pcsc::PcscLibrary::load();
    if (!library) {
        return std::unexpected(std::move(library).error());
    }
    return std::shared_ptr<hw::pcsc::IPcscApi>(std::move(*library));
}

} // namespace hwio::device
