// The portable ZIP's marker file next to the executable (plan/features/0065, ADR-0446).
//
// The executable's path comes from GetModuleFileNameW (Win32, not a vendor SDK): the module handle
// nullptr means "the executable of this process"; nothing is opened, so nothing needs closing.
// The buffer grows up to the longest path Windows supports (32767 wide characters).

// NOMINMAX and WIN32_LEAN_AND_MEAN are set by libs/core/CMakeLists.txt.
#include <windows.h>
// <windows.h> comes first; this comment ends the include block.
#include "portable_marker.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>

namespace hwio::detail {

namespace {

constexpr std::size_t initialPathLength = MAX_PATH;
constexpr std::size_t maxPathLength = 32767;

// The full path of this process's executable; empty when it cannot be determined.
std::filesystem::path executablePath() {
    std::wstring buffer(initialPathLength, L'\0');
    while (true) {
        const DWORD length =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return {};
        }
        // A result that fills the whole buffer was truncated (ERROR_INSUFFICIENT_BUFFER): retry
        // with a larger buffer.
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer);
        }
        if (buffer.size() >= maxPathLength) {
            return {};
        }
        buffer.resize(std::min(buffer.size() * 2, maxPathLength));
    }
}

} // namespace

bool portableMarkerNextToExecutable() {
    const std::filesystem::path executable = executablePath();
    if (executable.empty()) {
        return false;
    }
    std::error_code error;
    return std::filesystem::is_regular_file(executable.parent_path() / L"portable", error);
}

} // namespace hwio::detail
