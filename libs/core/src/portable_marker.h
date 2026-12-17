#pragma once

// Windows only (plan/features/0065, ADR-0446): is the portable ZIP's marker file "portable" next
// to this process's executable? Implemented in portable_marker_win.cpp; used by packageKind().

namespace hwio::detail {

// True when a regular file named "portable" is in the folder of the running executable (found
// through the OS, GetModuleFileNameW, so it works before a QCoreApplication exists). False when
// the folder cannot be determined.
[[nodiscard]] bool portableMarkerNextToExecutable();

} // namespace hwio::detail
