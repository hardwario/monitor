#include "hwio/core/version.h"

#include "hwio/core/package_kind.h"
#include "hwio/core/version_generated.h"

#ifdef _WIN32
#include "portable_marker.h"
#endif

#include <QtVersion> // qVersion()

#include <string_view>

namespace hwio {

namespace {

#ifdef _WIN32
constexpr bool onWindows = true;
#else
constexpr bool onWindows = false;
#endif

bool portableMarkerPresent() {
#ifdef _WIN32
    return detail::portableMarkerNextToExecutable();
#else
    return false; // the marker is only looked for on Windows (ADR-0446)
#endif
}

} // namespace

BuildInfo buildInfo() {
    return BuildInfo{
        .version = generated::version,
        .gitHash = generated::gitHash,
        .compiler = generated::compiler,
        .qtRuntime = std::string_view(qVersion()),
        .qtCompiled = generated::qtCompiled,
        .packageKind = generated::packageKind,
    };
}

std::string_view packageKind() {
    // A function-local static: initialized once, thread-safe (C++11 "magic statics").
    static const std::string_view kind =
        detail::resolvePackageKind(generated::packageKind, onWindows, portableMarkerPresent());
    return kind;
}

namespace detail {

std::string_view resolvePackageKind(std::string_view compiled, bool windows, bool markerPresent) {
    if (windows && markerPresent) {
        return "zip";
    }
    return compiled;
}

} // namespace detail

} // namespace hwio
