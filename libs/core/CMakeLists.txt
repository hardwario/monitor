# libs/core - hwio::Error, Result, JSON, logging, settings, bounded buffers, i18n, build info.
# Backend library: QtCore only (ADR-0004), static (ADR-0022).

hwio_add_backend_library(hwio_core
    include/hwio/core/app_identity.h
    include/hwio/core/bounded_queue.h
    include/hwio/core/crash_handler.h
    include/hwio/core/docs_urls.h
    include/hwio/core/error.h
    include/hwio/core/firmware_identity.h
    include/hwio/core/i18n.h
    include/hwio/core/json.h
    include/hwio/core/localized_text.h
    include/hwio/core/log.h
    include/hwio/core/owner_only.h
    include/hwio/core/result.h
    include/hwio/core/ring_buffer.h
    include/hwio/core/settings.h
    include/hwio/core/text_sanitizer.h
    include/hwio/core/usb_hotplug_monitor.h
    include/hwio/core/usb_probe_scanner.h
    include/hwio/core/version.h
    src/app_identity.cpp
    src/crash_handler.cpp
    src/docs_urls.cpp
    src/error.cpp
    src/i18n.cpp
    src/json.cpp
    src/localized_text.cpp
    src/log.cpp
    src/owner_only.cpp
    src/settings.cpp
    src/settings_internal.h
    src/text_sanitizer.cpp
    src/usb_hotplug_match.cpp
    src/usb_hotplug_match.h
    src/usb_hotplug_monitor.cpp
    src/usb_probe_cfgmgr.cpp
    src/usb_probe_cfgmgr.h
    src/usb_probe_scanner.cpp
    src/version.cpp)
add_library(hwio::core ALIAS hwio_core)

target_include_directories(hwio_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hwio_core
    PUBLIC Qt6::Core
    PRIVATE hwio::version_info)
# Plan 0078 step 8b (ADR-0514): IUsbHotplugMonitor is a QObject (signal).
set_target_properties(hwio_core PROPERTIES AUTOMOC ON)

# Crash handler (ADR-0123, plan/features/0015 B1): the platform part.
if(WIN32)
    # Plan 0065 (ADR-0446): the portable ZIP's marker next to the executable.
    target_sources(hwio_core PRIVATE src/crash_handler_win.cpp src/portable_marker.h
        src/portable_marker_win.cpp)
    target_compile_definitions(hwio_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    # MiniDumpWriteDump: dbghelp is a Windows system library (not a vendor SDK).
    target_link_libraries(hwio_core PRIVATE dbghelp)
    # Plan 0047 A2 (ADR-0370): J-Link USB scan; cfgmgr32 is a Windows system library.
    target_sources(hwio_core PRIVATE src/usb_probe_scanner_win.cpp)
    target_link_libraries(hwio_core PRIVATE cfgmgr32)
    # Plan 0078 step 8b (ADR-0508, ADR-0514): USB hot-plug notifications, cfgmgr32 as above.
    target_sources(hwio_core PRIVATE src/usb_hotplug_monitor_win.cpp)
else()
    target_sources(hwio_core PRIVATE src/crash_handler_posix.cpp)
endif()

# Plan 0078 step 8b (ADR-0508, ADR-0514): USB hot-plug notifications. macOS: IOKit and
# CoreFoundation are system frameworks (not a vendor SDK). Linux: netlink uevents, no library.
if(APPLE)
    target_sources(hwio_core PRIVATE src/usb_hotplug_monitor_mac.cpp)
    target_link_libraries(hwio_core PRIVATE "-framework IOKit" "-framework CoreFoundation")
elseif(UNIX)
    target_sources(hwio_core PRIVATE src/usb_hotplug_linux.h src/usb_hotplug_monitor_linux.cpp)
endif()

if(HWIO_BUILD_TESTS)
    add_subdirectory(tests)
endif()
