#include "no_probe.h"

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/usb_probe_scanner.h"
#include "hwio/diag/usb_access.h"

#include <QString>
#include <QtEnvironmentVariables>
#include <QtGlobal>

#include <filesystem>
#include <functional>
#include <memory>
#include <utility>

namespace hwio::device::detail {

std::shared_ptr<diag::IUsbProbeScanner>
defaultUsbProbeScanner(const std::filesystem::path& sysfsRoot) {
#ifdef HWIO_TEST_OVERRIDES
    // Test builds only (CMake option HWIO_TEST_OVERRIDES; like HWIO_CATALOG_URL).
    const QString override = qEnvironmentVariable("HWIO_TEST_USB_SYSFS_ROOT");
    if (!override.isEmpty()) {
        return diag::sysfsUsbProbeScanner(std::filesystem::path(override.toStdU16String()));
    }
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    (void)sysfsRoot;
    return diag::platformUsbProbeScanner();
#else
    return diag::sysfsUsbProbeScanner(sysfsRoot);
#endif
}

Error refineNoProbe(const Error& original, diag::IUsbProbeScanner& scanner) {
    Error refined = diag::noProbeError(scanner.scan());
    if (refined.code == ErrorCode::ProbeNotFound) {
        setText(refined, ErrorText::Message, textOf(original, ErrorText::Message)); // ADR-0374
    }
    if (!original.detail.empty()) {
        refined.detail =
            refined.detail.empty() ? original.detail : refined.detail + "; " + original.detail;
    }
    return refined;
}

UsbRoots usbRoots(const std::filesystem::path& sysfsRoot, const std::filesystem::path& devRoot) {
#ifdef HWIO_TEST_OVERRIDES
    // The same override as defaultUsbProbeScanner(): the access check reads the same tree.
    const QString override = qEnvironmentVariable("HWIO_TEST_USB_SYSFS_ROOT");
    if (!override.isEmpty()) {
        const std::filesystem::path root(override.toStdU16String());
        return UsbRoots{.sysfs = root, .dev = root.parent_path() / "dev"};
    }
#endif
    return UsbRoots{.sysfs = sysfsRoot, .dev = devRoot};
}

Error explainProbeError(Error error, bool networkProbe, const std::function<bool()>& noneListed,
                        const UsbRoots& roots,
                        const std::shared_ptr<diag::IUsbProbeScanner>& scanner) {
    if (networkProbe) {
        return error; // R2: says what is wrong; a USB scan or access check would hide it
    }
    if (error.code != ErrorCode::ProbeOpenFailed && error.code != ErrorCode::ProbeNotFound) {
        return error;
    }
    // ADR-0072 (review V7): without access the library may not list the probe at all, so this
    // takes precedence over the USB scan.
    if (const auto devices = diag::checkUsbAccess(roots.sysfs, roots.dev)) {
        if (auto denied = diag::usbAccessDeniedError(*devices)) {
            denied->detail += "; " + error.detail;
            return std::move(*denied);
        }
    }
    if (error.code != ErrorCode::ProbeNotFound || !noneListed()) {
        return error;
    }
    const std::shared_ptr<diag::IUsbProbeScanner> used =
        scanner ? scanner : defaultUsbProbeScanner(roots.sysfs);
    return refineNoProbe(error, *used);
}

} // namespace hwio::device::detail
