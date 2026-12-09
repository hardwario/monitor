# Install tree, deployment and packages (plan/features/0015, ADR-0117 - ADR-0126).
#
# HWIO_PACKAGE_KIND (cache, default "dev") says how the build is distributed; it is compiled into
# hwio/core/package_kind.h (BuildInfo::packageKind, `hwio --version --json` "package", the
# diagnostic report, Settings > About):
#   dev           every normal build; `cmake --install` gives the plain layout below
#   appimage      Linux AppImage (packaging/linux/build-appimage.sh), install prefix = AppDir
#   deb           Linux .deb (CPack DEB), files under /opt/hardwario-monitor (ADR-0121)
#   macos-bundle  macOS "HARDWARIO Monitor.app" in a DMG (ADR-0120, ADR-0126)
#   msi           Windows per-machine MSI (CPack WIX, ADR-0117)
# The *-package presets set it; the Linux package job configures the same build tree once for
# "deb" and once for "appimage" (only version.cpp is rebuilt, ADR-0121: one Linux build feeds both).
#
# Installed layout (relative to the install prefix):
#   Linux    <app>/bin/{hwio-monitor,hwio,qt.conf}, <app>/lib (Qt), <app>/plugins, <app>/qml,
#            <app>/translations, <app>/licenses; <app> = "" (dev), "usr" (appimage, prefix =
#            AppDir), "opt/hardwario-monitor" (deb, prefix = /). RPATH $ORIGIN/../lib.
#            deb and appimage also: usr/share/{applications,metainfo,icons/hicolor}; deb also
#            usr/lib/udev/rules.d/60-hardwario-jlink.rules and the usr/bin/{hwio-monitor,hwio} links.
#   macOS    "HARDWARIO Monitor.app"/Contents/{MacOS/{hwio-monitor,hwio}, Frameworks, PlugIns,
#            Resources/{qml,translations,licenses,hwio-monitor.icns}}
#   Windows  hwio-monitor.exe, hwio.exe, Qt DLLs, plugins/, qml/, translations/, licenses/, MSVC
#            runtime DLLs (app-local), qt.conf
#
# Deployment: qt_generate_deploy_script() runs cmake/HWioDeploy.cmake.in at install time. Linux
# copies an explicit allow-list of Qt plugins and QML modules (the build keeps
# QT_QML_MODULE_NO_IMPORT_SCAN ON, so qt_generate_deploy_qml_app_script() has no import list) and
# the Qt libraries they need (file(GET_RUNTIME_DEPENDENCIES), Qt's lib directory only); macOS uses
# macdeployqt and Windows windeployqt through qt_deploy_runtime_dependencies() (both scan
# app/gui/qml themselves). Only the Qt catalogs of HWIO_QT_LOCALES are deployed (ADR-0027, ADR-0211).
#
# Functions:
#   hwio_generate_package_kind_header()  before the libraries (generated/hwio/core/package_kind.h)
#   hwio_add_packaging()                 at the end of the top-level CMakeLists.txt: install rules,
#                                       deploy script, CPack, installed-tree tests
include_guard(GLOBAL)

set(HWIO_PACKAGE_KINDS dev appimage deb macos-bundle msi)
set(HWIO_PACKAGE_KIND "dev" CACHE STRING "How this build is distributed: ${HWIO_PACKAGE_KINDS}")
set_property(CACHE HWIO_PACKAGE_KIND PROPERTY STRINGS ${HWIO_PACKAGE_KINDS})
if(NOT HWIO_PACKAGE_KIND IN_LIST HWIO_PACKAGE_KINDS)
    message(FATAL_ERROR
        "HWIO_PACKAGE_KIND '${HWIO_PACKAGE_KIND}' is not one of: ${HWIO_PACKAGE_KINDS}.")
endif()
if((HWIO_PACKAGE_KIND MATCHES "^(appimage|deb)$" AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
   OR (HWIO_PACKAGE_KIND STREQUAL "macos-bundle" AND NOT APPLE)
   OR (HWIO_PACKAGE_KIND STREQUAL "msi" AND NOT WIN32))
    message(FATAL_ERROR
        "HWIO_PACKAGE_KIND '${HWIO_PACKAGE_KIND}' does not match this OS (${CMAKE_SYSTEM_NAME}).")
endif()

# Application id (ADR-0018): desktop file, metainfo, icon name, AppUserModelID.
set(HWIO_APP_ID "com.hardwario.monitor")
set(HWIO_PRODUCT_NAME "HARDWARIO Monitor")
set(HWIO_VENDOR "HARDWARIO a.s.")
set(HWIO_MACOS_BUNDLE_DIR "HARDWARIO Monitor.app")

# Linux: the application directory inside the install prefix.
if(HWIO_PACKAGE_KIND STREQUAL "deb")
    set(HWIO_INSTALL_APPDIR "opt/hardwario-monitor")
elseif(HWIO_PACKAGE_KIND STREQUAL "appimage")
    set(HWIO_INSTALL_APPDIR "usr")
else()
    set(HWIO_INSTALL_APPDIR "")
endif()

# Install-relative directories per OS (also used by the GUI's LicensesModel through
# hwio/core/package_kind.h - keep them in sync with app/gui/src/install_paths.cpp).
if(APPLE)
    set(HWIO_INSTALL_BINDIR "${HWIO_MACOS_BUNDLE_DIR}/Contents/MacOS")
    set(HWIO_INSTALL_LICENSEDIR "${HWIO_MACOS_BUNDLE_DIR}/Contents/Resources/licenses")
elseif(WIN32)
    set(HWIO_INSTALL_BINDIR ".")
    set(HWIO_INSTALL_LICENSEDIR "licenses")
else()
    if(HWIO_INSTALL_APPDIR)
        set(_hwio_app "${HWIO_INSTALL_APPDIR}/")
    else()
        set(_hwio_app "")
    endif()
    set(HWIO_INSTALL_BINDIR "${_hwio_app}bin")
    set(HWIO_INSTALL_LIBDIR "${_hwio_app}lib")
    set(HWIO_INSTALL_PLUGINSDIR "${_hwio_app}plugins")
    set(HWIO_INSTALL_QMLDIR "${_hwio_app}qml")
    set(HWIO_INSTALL_TRANSLATIONSDIR "${_hwio_app}translations")
    set(HWIO_INSTALL_LICENSEDIR "${_hwio_app}licenses")
    unset(_hwio_app)
endif()

# Qt plugins deployed on Linux (relative to Qt's plugin directory); everything else that Qt's
# deploy API would take for the linked modules (qmltooling, generic, egldeviceintegrations,
# platformthemes, networkinformation, other platforms, ...) is left out.
set(HWIO_LINUX_QT_PLUGINS
    platforms/libqxcb.so
    platforms/libqwayland-egl.so
    platforms/libqwayland-generic.so
    platforms/libqoffscreen.so
    xcbglintegrations/libqxcb-glx-integration.so
    xcbglintegrations/libqxcb-egl-integration.so
    wayland-shell-integration/libxdg-shell.so
    wayland-decoration-client/libbradient.so
    wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
    platforminputcontexts/libcomposeplatforminputcontextplugin.so
    platforminputcontexts/libibusplatforminputcontextplugin.so
    imageformats/libqsvg.so
    imageformats/libqjpeg.so
    imageformats/libqico.so
    iconengines/libqsvgicon.so
    tls/libqopensslbackend.so
    tls/libqcertonlybackend.so
    # Plan 0068 (ADR-0463): the database of saved STICKERs (Qt SQL, SQLite driver only).
    # Qt D-Bus (QtKeychain's Secret Service) and Qt Multimedia (the batch result sound, ADR-0469)
    # are libraries only, deployed with the other Qt libraries; Qt Multimedia without a backend
    # plugin (cmake/HWioDeploy.cmake.in).
    sqldrivers/libqsqlite.so)

# QML modules deployed on Linux (directories below Qt's qml directory): the imports of app/gui/qml
# and their dependencies (QtQuick.Controls with the Material style and its Basic fallback; the
# Controls' optional imports of the other styles are left out).
set(HWIO_LINUX_QML_MODULES
    QML
    QtQml
    QtQml/Models
    QtQml/WorkerScript
    QtQuick
    QtQuick/Window
    QtQuick/Layouts
    QtQuick/Templates
    QtQuick/Shapes
    QtQuick/Effects
    QtQuick/Controls
    QtQuick/Controls/impl
    QtQuick/Controls/Basic
    QtQuick/Controls/Basic/impl
    QtQuick/Controls/Material
    QtQuick/Controls/Material/impl
    QtQuick/Dialogs
    QtQuick/Dialogs/quickimpl
    Qt/labs/folderlistmodel)

# Qt translation catalogs deployed for each UI language other than English (ADR-0027, ADR-0211);
# missing catalogs (e.g. qtdeclarative_cs, qtconnectivity_sk in some Qt versions) are skipped.
set(HWIO_QT_CATALOGS qtbase qtdeclarative qtconnectivity qtwebsockets)
set(HWIO_QT_LOCALES cs de pl sk)

function(hwio_generate_package_kind_header)
    configure_file(
        "${PROJECT_SOURCE_DIR}/cmake/package_kind.h.in"
        "${PROJECT_BINARY_DIR}/generated/hwio/core/package_kind.h"
        @ONLY)
endfunction()

# ---- Linux desktop integration (deb, appimage) ----------------------------------------------------
function(_hwio_install_linux_desktop_files)
    set(_linux "${PROJECT_SOURCE_DIR}/packaging/linux")
    set(_icons "${PROJECT_SOURCE_DIR}/packaging/common/icons")
    string(TIMESTAMP _date "%Y-%m-%d" UTC)
    set(HWIO_RELEASE_DATE "${_date}")
    configure_file("${_linux}/${HWIO_APP_ID}.metainfo.xml.in"
        "${PROJECT_BINARY_DIR}/packaging/${HWIO_APP_ID}.metainfo.xml" @ONLY)
    install(FILES "${_linux}/${HWIO_APP_ID}.desktop" DESTINATION "usr/share/applications")
    install(FILES "${PROJECT_BINARY_DIR}/packaging/${HWIO_APP_ID}.metainfo.xml"
        DESTINATION "usr/share/metainfo")
    foreach(_size IN ITEMS 16 24 32 48 64 128 256 512)
        install(FILES "${_icons}/hwio-monitor-${_size}.png"
            DESTINATION "usr/share/icons/hicolor/${_size}x${_size}/apps"
            RENAME "${HWIO_APP_ID}.png")
    endforeach()
endfunction()

# ---- the deploy script -----------------------------------------------------------------------------
# cmake/HWioDeploy.cmake.in (configured with @ONLY) is included by Qt's generated deploy script, so
# it runs at install time with Qt's deploy API (qt_deploy_runtime_dependencies & co.).
function(_hwio_add_deploy_script)
    list(JOIN HWIO_LINUX_QT_PLUGINS " " HWIO_LINUX_QT_PLUGINS)
    list(JOIN HWIO_LINUX_QML_MODULES " " HWIO_LINUX_QML_MODULES)
    set(HWIO_DEPLOY_QML_SOURCE "${PROJECT_SOURCE_DIR}/app/gui/qml")
    set(HWIO_DEPLOY_QT_PLUGINS_DIR "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}")
    set(HWIO_DEPLOY_QT_LIB_DIR "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_LIBS}")
    set(HWIO_DEPLOY_QT_QML_DIR "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}")
    set(HWIO_DEPLOY_QT_TRANSLATIONS_DIR "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}")
    if(APPLE)
        set(HWIO_DEPLOY_OS "macos")
    elseif(WIN32)
        set(HWIO_DEPLOY_OS "windows")
    else()
        set(HWIO_DEPLOY_OS "linux")
    endif()
    # Qt's deploy API walks hwio-monitor's dependencies from this (top-level) directory, so the GUI
    # Qt modules found in app/gui must be known here too.
    find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Qml Quick QuickControls2)
    set(_script "${PROJECT_BINARY_DIR}/packaging/hwio_deploy.cmake")
    # @VARIABLES@ first, then the generator expressions ($<TARGET_FILE:...>).
    configure_file("${PROJECT_SOURCE_DIR}/cmake/HWioDeploy.cmake.in" "${_script}.in" @ONLY)
    file(GENERATE OUTPUT "${_script}" INPUT "${_script}.in")
    qt_generate_deploy_script(
        TARGET hwio-monitor
        OUTPUT_SCRIPT _hwio_deploy_script
        CONTENT "include(\"${_script}\")")
    install(SCRIPT "${_hwio_deploy_script}")
endfunction()

# ---- Windows: MSVC runtime app-local ------------------------------------------------------------
function(_hwio_install_msvc_runtime)
    # clang-cl links the MSVC STL; the redistributable DLLs come from the VS Build Tools
    # (vcvars sets VCToolsRedistDir). The MSI does not install the VC++ redistributable.
    # Forward slashes: the paths end up in cmake_install.cmake, where "\P" is an escape sequence.
    file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" _redist)
    if(NOT _redist)
        message(FATAL_ERROR
            "HWIO_PACKAGE_KIND=msi needs the MSVC redistributable DLLs: configure from a VS developer "
            "prompt (VCToolsRedistDir is not set).")
    endif()
    file(GLOB _crt_dirs LIST_DIRECTORIES true "${_redist}/x64/Microsoft.VC*.CRT")
    list(SORT _crt_dirs)
    list(POP_BACK _crt_dirs _crt)
    if(NOT _crt)
        message(FATAL_ERROR "No Microsoft.VC*.CRT directory in ${_redist}/x64.")
    endif()
    file(GLOB _dlls "${_crt}/vcruntime140*.dll" "${_crt}/msvcp140*.dll")
    if(NOT _dlls)
        message(FATAL_ERROR "No MSVC runtime DLLs in ${_crt}.")
    endif()
    message(STATUS "MSVC runtime (app-local): ${_crt}")
    install(FILES ${_dlls} DESTINATION ".")
endfunction()

# ---- installed-tree tests --------------------------------------------------------------------------
function(_hwio_add_installed_tree_tests)
    # Not under ThreadSanitizer: the installed GUI runs Qt's uninstrumented threads (QML engine,
    # scene graph), which TSan reports (exit code 66), as documented for the network tests in
    # libs/firmware/tests/CMakeLists.txt. Every other preset runs it.
    if("thread" IN_LIST HWIO_SANITIZERS)
        return()
    endif()
    set(_prefix "${PROJECT_BINARY_DIR}/installed-tree")
    if(APPLE)
        set(_bin "${_prefix}/${HWIO_INSTALL_BINDIR}")
    elseif(WIN32)
        set(_bin "${_prefix}")
    else()
        set(_bin "${_prefix}/${HWIO_INSTALL_BINDIR}")
    endif()
    add_test(NAME Packaging.InstalledTreeSelfTest
        COMMAND "${CMAKE_COMMAND}"
            "-DHWIO_BUILD_DIR=${PROJECT_BINARY_DIR}"
            "-DHWIO_PREFIX=${_prefix}"
            "-DHWIO_BIN_DIR=${_bin}"
            "-DHWIO_PACKAGE_KIND=${HWIO_PACKAGE_KIND}"
            "-DHWIO_CONFIG=$<CONFIG>"
            -P "${PROJECT_SOURCE_DIR}/cmake/HWioInstalledTreeTest.cmake")
    set_tests_properties(Packaging.InstalledTreeSelfTest PROPERTIES
        LABELS "package"
        # 600 s: the macos-asan runner needed 221 s on a good run and timed out at 300 s on a
        # slower one (2026-11-24).
        TIMEOUT 600
        RUN_SERIAL TRUE)
    if(APPLE OR WIN32)
        set_tests_properties(Packaging.InstalledTreeSelfTest PROPERTIES
            FIXTURES_SETUP hwio_installed_tree)
    endif()
    if(APPLE)
        # ADR-0126 / plan 0015 D2: the installed bundle signed ad hoc, inside-out, with the
        # hardened runtime; the entitlements of both binaries are checked (sign-and-notarize.sh).
        add_test(NAME Packaging.MacosSignatureAndEntitlements
            COMMAND "${PROJECT_SOURCE_DIR}/packaging/macos/sign-and-notarize.sh" sign
                "${_prefix}/${HWIO_MACOS_BUNDLE_DIR}" -)
        set_tests_properties(Packaging.MacosSignatureAndEntitlements PROPERTIES
            LABELS "package"
            FIXTURES_REQUIRED hwio_installed_tree
            RUN_SERIAL TRUE)
    endif()
    if(WIN32)
        # Plan 0065 (ADR-0446): the installed tree copied to a sibling folder (with a space) plus
        # the marker file "portable" reports the package kind "zip" and passes --self-test.
        add_test(NAME Packaging.PortableTreeSelfTest
            COMMAND "${CMAKE_COMMAND}"
                "-DHWIO_BUILD_DIR=${PROJECT_BINARY_DIR}"
                "-DHWIO_PREFIX=${_prefix}"
                "-DHWIO_BIN_DIR=${_bin}"
                "-DHWIO_PACKAGE_KIND=${HWIO_PACKAGE_KIND}"
                "-DHWIO_PORTABLE_DIR=${PROJECT_BINARY_DIR}/portable tree"
                -P "${PROJECT_SOURCE_DIR}/cmake/HWioInstalledTreeTest.cmake")
        set_tests_properties(Packaging.PortableTreeSelfTest PROPERTIES
            LABELS "package"
            FIXTURES_REQUIRED hwio_installed_tree
            TIMEOUT 600
            RUN_SERIAL TRUE)
    endif()
    add_test(NAME Packaging.LicenceTableCoversCpmDependencies
        COMMAND "${CMAKE_COMMAND}"
            "-DHWIO_DEPS_FILE=${PROJECT_SOURCE_DIR}/cmake/HWioDeps.cmake"
            -P "${PROJECT_SOURCE_DIR}/packaging/common/licenses.cmake")
    set_tests_properties(Packaging.LicenceTableCoversCpmDependencies PROPERTIES LABELS "package")
endfunction()

# ---- CPack -----------------------------------------------------------------------------------------
function(_hwio_configure_cpack)
    set(CPACK_PACKAGE_NAME "hwio-monitor")
    set(CPACK_PACKAGE_VENDOR "${HWIO_VENDOR}")
    set(CPACK_PACKAGE_VERSION "${HWIO_VERSION_NUMERIC}")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
        "Console, log and flashing tool for HARDWARIO devices")
    set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/hardwario/monitor")
    set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
    set(CPACK_PACKAGE_DIRECTORY "${PROJECT_BINARY_DIR}/packages")
    set(CPACK_STRIP_FILES OFF) # symbols are split by the release workflow (ADR-0123)
    # The version in artifact names (ADR-0125): the tag's version; build metadata with '.'.
    string(REPLACE "+" "." HWIO_VERSION_FILE_NAME "${HWIO_VERSION}")

    if(HWIO_PACKAGE_KIND STREQUAL "deb")
        include("${PROJECT_SOURCE_DIR}/packaging/linux/deb/cpack-deb.cmake")
    elseif(HWIO_PACKAGE_KIND STREQUAL "msi")
        include("${PROJECT_SOURCE_DIR}/packaging/windows/wix/cpack-wix.cmake")
    else()
        # dev / appimage / macos-bundle are not built by CPack (AppImage: build-appimage.sh,
        # DMG: packaging/macos/create-dmg.sh); a TGZ of the install tree is the fallback.
        set(CPACK_GENERATOR "TGZ")
    endif()
    include(CPack)
endfunction()

# Plan 0041 (ADR-0342): the OpenSSL 3 libcrypto shipped in the Windows and macOS packages, loaded
# at runtime by libs/crypto (CryptoLibrary): libcrypto-3-x64.dll next to the executables,
# libcrypto.3.dylib in Contents/Frameworks. The file comes from a pinned OpenSSL build (version and
# SHA-256 in packaging/README.md, "OpenSSL"); it is a binary and never committed. Linux packages
# use the system libcrypto (deb Depends: libssl3).
set(HWIO_LIBCRYPTO "" CACHE FILEPATH
    "Windows/macOS packaging: the pinned OpenSSL 3 libcrypto to ship (libcrypto-3-x64.dll / libcrypto.3.dylib)")
set(HWIO_LIBCRYPTO_SHA256 "" CACHE STRING "Expected SHA-256 of HWIO_LIBCRYPTO (checked at configure)")
set(HWIO_OPENSSL_VERSION "" CACHE STRING "OpenSSL version of HWIO_LIBCRYPTO (third-party notices)")

# Plan 0041 step 15 (ADR-0504): the Windows and macOS CI test jobs. HWIO_TEST_LIBCRYPTO (the same
# pinned build, packaging/openssl/) is copied next to every executable of this project in the build
# tree: the test executables, hwio, and hwio-monitor (macOS: its bundle's Contents/MacOS). That is
# where CryptoLibrary looks in every build type, with or without HWIO_TEST_OVERRIDES
# (libcrypto-3-x64.dll / libcrypto.3.dylib next to the executable). Builds without a package kind
# only: in a package build the copy would end up in the bundle's Contents/MacOS, next to the
# signed one in Contents/Frameworks.
set(HWIO_TEST_LIBCRYPTO "" CACHE FILEPATH
    "Windows/macOS development and CI builds: libcrypto copied next to every executable in the build tree")

function(_hwio_collect_executables dir out_var)
    set(_found "${${out_var}}")
    get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(_target IN LISTS _targets)
        get_target_property(_type "${_target}" TYPE)
        if(_type STREQUAL "EXECUTABLE")
            list(APPEND _found "${_target}")
        endif()
    endforeach()
    get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach(_subdir IN LISTS _subdirs)
        # This project's directories only, not the CPM dependencies (.cpm-cache, _deps).
        cmake_path(IS_PREFIX PROJECT_SOURCE_DIR "${_subdir}" NORMALIZE _ours)
        cmake_path(IS_PREFIX PROJECT_BINARY_DIR "${_subdir}" NORMALIZE _in_build)
        if(_ours AND NOT _in_build AND NOT _subdir MATCHES "/\\.cpm-cache/")
            _hwio_collect_executables("${_subdir}" _found)
        endif()
    endforeach()
    set(${out_var} "${_found}" PARENT_SCOPE)
endfunction()

# Called at the end of the top-level CMakeLists.txt, when every executable exists.
function(hwio_copy_test_libcrypto)
    if(HWIO_TEST_LIBCRYPTO STREQUAL "")
        return()
    endif()
    if(NOT HWIO_PACKAGE_KIND STREQUAL "dev")
        message(FATAL_ERROR "HWIO_TEST_LIBCRYPTO is for builds without a package kind; package builds "
                            "ship HWIO_LIBCRYPTO (HWIO_PACKAGE_KIND=${HWIO_PACKAGE_KIND}).")
    endif()
    if(WIN32)
        set(_name "libcrypto-3-x64.dll")
    elseif(APPLE)
        set(_name "libcrypto.3.dylib")
    else()
        message(FATAL_ERROR "HWIO_TEST_LIBCRYPTO is for Windows and macOS; Linux uses the system libcrypto.")
    endif()
    file(TO_CMAKE_PATH "${HWIO_TEST_LIBCRYPTO}" _lib)
    cmake_path(GET _lib FILENAME _file_name)
    if(NOT _file_name STREQUAL _name)
        message(FATAL_ERROR "HWIO_TEST_LIBCRYPTO must be a ${_name}: ${_lib}")
    endif()
    if(NOT EXISTS "${_lib}")
        message(FATAL_ERROR "HWIO_TEST_LIBCRYPTO does not exist: ${_lib}")
    endif()
    set(_executables "")
    _hwio_collect_executables("${PROJECT_SOURCE_DIR}" _executables)
    # The directories go through a generated file (one short command line, also for cmd.exe).
    set(_dirs "")
    foreach(_exe IN LISTS _executables)
        string(APPEND _dirs "$<TARGET_FILE_DIR:${_exe}>\n")
    endforeach()
    set(_list "${PROJECT_BINARY_DIR}/hwio_test_libcrypto_dirs.txt")
    file(GENERATE OUTPUT "${_list}" CONTENT "${_dirs}")
    list(LENGTH _executables _count)
    add_custom_target(hwio_test_libcrypto ALL
        COMMAND "${CMAKE_COMMAND}" "-DHWIO_LIBCRYPTO_FILE=${_lib}" "-DHWIO_DIRS_FILE=${_list}"
                -P "${PROJECT_SOURCE_DIR}/cmake/HWioCopyTestLibcrypto.cmake"
        COMMENT "Copying ${_name} next to ${_count} executables (HWIO_TEST_LIBCRYPTO)"
        VERBATIM)
    message(STATUS "HWIO_TEST_LIBCRYPTO: ${_name} next to ${_count} executables")
endfunction()

function(_hwio_install_libcrypto destination)
    if(HWIO_LIBCRYPTO STREQUAL "")
        message(WARNING "HWIO_LIBCRYPTO is not set: the package has no libcrypto and the encrypted "
                        "STICKER commands fail with dependency.crypto_not_found (plan 0041).")
        return()
    endif()
    # Forward slashes: a Windows path with backslashes would be read as escapes in cmake_install.cmake.
    file(TO_CMAKE_PATH "${HWIO_LIBCRYPTO}" _lib)
    if(NOT EXISTS "${_lib}")
        message(FATAL_ERROR "HWIO_LIBCRYPTO does not exist: ${_lib}")
    endif()
    file(SHA256 "${_lib}" _hash)
    if(NOT HWIO_LIBCRYPTO_SHA256 STREQUAL "" AND NOT _hash STREQUAL HWIO_LIBCRYPTO_SHA256)
        message(FATAL_ERROR "HWIO_LIBCRYPTO SHA-256 ${_hash} != HWIO_LIBCRYPTO_SHA256 ${HWIO_LIBCRYPTO_SHA256}")
    endif()
    install(FILES "${_lib}" DESTINATION "${destination}")
endfunction()

function(hwio_add_packaging)
    # Executables.
    if(APPLE)
        # The bundle directory gets its user-visible name at install; CFBundleExecutable stays
        # hwio-monitor.
        install(DIRECTORY "$<TARGET_BUNDLE_DIR:hwio-monitor>/"
            DESTINATION "${HWIO_MACOS_BUNDLE_DIR}"
            USE_SOURCE_PERMISSIONS)
        set_target_properties(hwio PROPERTIES INSTALL_RPATH "@executable_path/../Frameworks")
        install(TARGETS hwio RUNTIME DESTINATION "${HWIO_INSTALL_BINDIR}")
        _hwio_install_libcrypto("${HWIO_MACOS_BUNDLE_DIR}/Contents/Frameworks")
    elseif(WIN32)
        install(TARGETS hwio-monitor hwio RUNTIME DESTINATION ".")
        _hwio_install_libcrypto(".")
        if(HWIO_PACKAGE_KIND STREQUAL "msi")
            _hwio_install_msvc_runtime()
        endif()
    else()
        set_target_properties(hwio-monitor hwio PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
        install(TARGETS hwio-monitor hwio RUNTIME DESTINATION "${HWIO_INSTALL_BINDIR}")
        if(HWIO_PACKAGE_KIND MATCHES "^(deb|appimage)$")
            _hwio_install_linux_desktop_files()
        endif()
        if(HWIO_PACKAGE_KIND STREQUAL "deb")
            # ADR-0072 / ADR-0121: J-Link USB access for the logged-in user.
            install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/60-hardwario-jlink.rules"
                DESTINATION "usr/lib/udev/rules.d")
            # ADR-0122: hwio-monitor and hwio on PATH (absolute links into /opt, Debian policy for
            # links between top-level directories).
            file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/packaging/usr-bin")
            foreach(_exe IN ITEMS hwio-monitor hwio)
                file(CREATE_LINK "/${HWIO_INSTALL_APPDIR}/bin/${_exe}"
                    "${PROJECT_BINARY_DIR}/packaging/usr-bin/${_exe}" SYMBOLIC)
                install(FILES "${PROJECT_BINARY_DIR}/packaging/usr-bin/${_exe}"
                    DESTINATION "usr/bin")
            endforeach()
        endif()
    endif()

    include("${PROJECT_SOURCE_DIR}/packaging/common/licenses.cmake")
    hwio_install_licenses("${HWIO_INSTALL_LICENSEDIR}")

    _hwio_add_deploy_script()
    _hwio_configure_cpack()

    if(HWIO_BUILD_TESTS)
        _hwio_add_installed_tree_tests()
    endif()
endfunction()
