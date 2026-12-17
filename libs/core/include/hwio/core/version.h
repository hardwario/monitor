#pragma once

// Build information. The version comes from git tags (cmake/HWioVersion.cmake).

#include <string_view>

namespace hwio {

struct BuildInfo {
    std::string_view version;    // semantic version, e.g. "2.0.0-dev+abc1234"
    std::string_view gitHash;    // short commit hash or "unknown"
    std::string_view compiler;   // e.g. "Clang 21.1.8"
    std::string_view qtRuntime;  // Qt version loaded at runtime (qVersion())
    std::string_view qtCompiled; // Qt version the build was compiled against
    // How this build is distributed as compiled (plan/features/0015): "appimage", "deb",
    // "macos-bundle", "msi" or "dev" (CMake cache variable HWIO_PACKAGE_KIND). What this copy
    // reports is packageKind() below (a portable copy on Windows: "zip").
    std::string_view packageKind;
};

[[nodiscard]] BuildInfo buildInfo();

// The package kind of this copy (plan/features/0065, ADR-0446): buildInfo().packageKind, except
// on Windows when the file "portable" is next to the executable: then "zip". Resolved once (first
// call), thread-safe; works before a QCoreApplication exists.
[[nodiscard]] std::string_view packageKind();

namespace detail {

// The rule of packageKind(): "zip" when `windows` and `markerPresent`, otherwise `compiled`.
[[nodiscard]] std::string_view resolvePackageKind(std::string_view compiled, bool windows,
                                                  bool markerPresent);

} // namespace detail

} // namespace hwio
