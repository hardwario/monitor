# Licence notices of the packages (ADR-0119, ADR-0206, plan/features/0015 A4).
#
# hwio_install_licenses(<destination>) installs into <destination> (the `licenses/` directory of the
# installed tree):
#   LICENSE                     MIT licence of HARDWARIO Monitor (ADR-0206)
#   Qt-LGPL-3.0.txt GPL-3.0.txt Qt's licence (LGPL-3.0) and the GPL-3.0 it references
#   Qt-SOURCE.txt               generated: the Qt version and the URL of its exact source archive
#                               (ADR-0230)
#   Inter-LICENSE.txt JetBrainsMono-OFL.txt   bundled fonts, OFL-1.1 (ADR-0048)
#   MaterialSymbols-Apache-2.0.txt            icons, Apache-2.0 (ADR-0060)
#   CLI11-BSD-3-Clause.txt replxx-LICENSE.md miniz-MIT.txt QtKeychain-BSD-3-Clause.txt
#   libsecret-LGPL-2.1.txt      libsecret, bundled in the AppImage only (plan 0068 E3)
#   THIRD-PARTY-NOTICES.txt     generated index (name, version, licence, URL, file) from the table
#                               below
#
# This file is also run in script mode (cmake -P) by the CTest
# Packaging.LicenceTableCoversCpmDependencies: every CPMAddPackage(NAME ...) of cmake/HWioDeps.cmake
# must have a row in HWIO_THIRD_PARTY (test-only dependencies with distributed = NO).

# One row per component: name | version | SPDX licence | URL | licence file(s) in licenses/ |
# distributed (YES = in the packages, NO = test-only, not shipped). `cpm:<name>` marks the rows
# that correspond to a CPM dependency of cmake/HWioDeps.cmake.
# The Qt row covers every Qt module the packages ship, Qt SQL (SQLite driver), Qt D-Bus (Linux) and
# Qt Multimedia (plan 0068, ADR-0469) included; no Qt Multimedia backend plugin and so no FFmpeg is
# shipped (cmake/HWioDeploy.cmake.in).
set(HWIO_THIRD_PARTY
    "Qt|@QT_VERSION@|LGPL-3.0-only|https://www.qt.io/|Qt-LGPL-3.0.txt, GPL-3.0.txt, Qt-SOURCE.txt|YES|"
    "CLI11|2.7.2|BSD-3-Clause|https://github.com/CLIUtils/CLI11|CLI11-BSD-3-Clause.txt|YES|cpm:CLI11"
    "replxx|1f149bfe20bf6e49c1afd4154eaf0032c8c2fda2|BSD-3-Clause|https://github.com/AmokHuginnsson/replxx|replxx-LICENSE.md|YES|cpm:replxx"
    "miniz|3.1.2|MIT|https://github.com/richgel999/miniz|miniz-MIT.txt|YES|cpm:miniz"
    # Plan 0068 (ADR-0464): the OS keychain for the master key of the saved STICKERs.
    "QtKeychain|0.18.0|BSD-3-Clause|https://github.com/frankosterfeld/qtkeychain|QtKeychain-BSD-3-Clause.txt|YES|cpm:qtkeychain"
    "GoogleTest|1.18.0|BSD-3-Clause|https://github.com/google/googletest|-|NO|cpm:googletest"
    "Inter|4.1|OFL-1.1|https://github.com/rsms/inter|Inter-LICENSE.txt|YES|"
    "JetBrains Mono|2.304|OFL-1.1|https://github.com/JetBrains/JetBrainsMono|JetBrainsMono-OFL.txt|YES|"
    "Material Symbols|bd8cb85bd4bad964fe6918f79665bb40c3a8efef|Apache-2.0|https://github.com/google/material-design-icons|MaterialSymbols-Apache-2.0.txt|YES|"
    # Plan 0041 (ADR-0342): libcrypto of OpenSSL 3 in the Windows and macOS packages (the system's
    # on Linux); the version is the one HWIO_LIBCRYPTO was built from (packaging/README.md).
    "OpenSSL libcrypto (Windows, macOS)|@HWIO_OPENSSL_VERSION@|Apache-2.0|https://www.openssl.org/|OpenSSL-Apache-2.0.txt|YES|"
    # Plan 0068 E3 (user decision 2026-12-07 "Bundle it"): QtKeychain links libsecret on Linux; the
    # AppImage carries the copy of its Ubuntu 22.04 build container (packaging/linux/Containerfile),
    # the .deb depends on the system's libsecret-1-0.
    "libsecret (AppImage)|0.20.5|LGPL-2.1-or-later|https://gitlab.gnome.org/GNOME/libsecret|libsecret-LGPL-2.1.txt|YES|")

if(CMAKE_SCRIPT_MODE_FILE)
    # ---- script mode: every CPM dependency has a row -------------------------------------------
    file(READ "${HWIO_DEPS_FILE}" _deps)
    string(REGEX MATCHALL "CPMAddPackage\\([ \t\r\n]*NAME[ \t]+[A-Za-z0-9_.-]+" _calls "${_deps}")
    set(_missing "")
    set(_count 0)
    foreach(_call IN LISTS _calls)
        string(REGEX REPLACE ".*NAME[ \t]+" "" _name "${_call}")
        math(EXPR _count "${_count} + 1")
        set(_found FALSE)
        foreach(_row IN LISTS HWIO_THIRD_PARTY)
            if(_row MATCHES "\\|cpm:${_name}$")
                set(_found TRUE)
            endif()
        endforeach()
        if(NOT _found)
            list(APPEND _missing "${_name}")
        endif()
    endforeach()
    if(_count EQUAL 0)
        message(FATAL_ERROR "No CPMAddPackage(NAME ...) found in ${HWIO_DEPS_FILE}.")
    endif()
    if(_missing)
        message(FATAL_ERROR
            "CPM dependencies without a licence row in packaging/common/licenses.cmake: ${_missing}. "
            "Add a row to HWIO_THIRD_PARTY and the licence text to packaging/common/licenses/.")
    endif()
    message(STATUS "Licence table covers all ${_count} CPM dependencies.")
    return()
endif()

include_guard(GLOBAL)

function(hwio_install_licenses destination)
    set(_src "${PROJECT_SOURCE_DIR}")
    set(_out "${PROJECT_BINARY_DIR}/licenses")
    file(MAKE_DIRECTORY "${_out}")

    # Qt-SOURCE.txt: the exact Qt version this build uses and its sources (ADR-0119, ADR-0230).
    set(_qt "${Qt6_VERSION}")
    string(REGEX MATCH "^[0-9]+\\.[0-9]+" _qt_minor "${_qt}")
    file(WRITE "${_out}/Qt-SOURCE.txt"
"HARDWARIO Monitor uses the Qt libraries, version ${_qt}, under the GNU Lesser General Public
License version 3 (Qt-LGPL-3.0.txt; it refers to GPL-3.0.txt). Qt is linked dynamically: the Qt
libraries are separate files in this installation and can be replaced by a modified version
(Qt-LGPL-3.0.txt describes these rights). HARDWARIO Monitor uses Qt unmodified.

The complete corresponding source code of this Qt version is available at
  https://download.qt.io/archive/qt/${_qt_minor}/${_qt}/single/qt-everywhere-src-${_qt}.tar.xz
  (all Qt ${_qt} sources: https://download.qt.io/archive/qt/${_qt_minor}/${_qt}/submodules/)
")

    # THIRD-PARTY-NOTICES.txt: the index of the shipped components.
    set(_text "HARDWARIO Monitor ${HWIO_VERSION} - third-party components\n")
    string(APPEND _text "The licence texts are in this directory (the file names below).\n\n")
    foreach(_row IN LISTS HWIO_THIRD_PARTY)
        string(REPLACE "@QT_VERSION@" "${_qt}" _row "${_row}")
        string(REPLACE "@HWIO_OPENSSL_VERSION@" "${HWIO_OPENSSL_VERSION}" _row "${_row}")
        string(REPLACE "|" ";" _fields "${_row}")
        list(GET _fields 0 _name)
        list(GET _fields 1 _version)
        list(GET _fields 2 _licence)
        list(GET _fields 3 _url)
        list(GET _fields 4 _files)
        list(GET _fields 5 _distributed)
        if(NOT _distributed STREQUAL "YES")
            continue()
        endif()
        string(APPEND _text "${_name} ${_version}\n  Licence: ${_licence}\n  ${_url}\n"
                            "  Text: ${_files}\n\n")
    endforeach()
    file(WRITE "${_out}/THIRD-PARTY-NOTICES.txt" "${_text}")

    install(FILES
        "${_src}/LICENSE"
        "${_src}/packaging/common/licenses/Qt-LGPL-3.0.txt"
        "${_src}/packaging/common/licenses/GPL-3.0.txt"
        "${_src}/packaging/common/licenses/CLI11-BSD-3-Clause.txt"
        "${_src}/packaging/common/licenses/replxx-LICENSE.md"
        "${_src}/packaging/common/licenses/miniz-MIT.txt"
        "${_src}/packaging/common/licenses/QtKeychain-BSD-3-Clause.txt"
        "${_src}/packaging/common/licenses/libsecret-LGPL-2.1.txt"
        "${_src}/app/gui/assets/fonts/Inter-LICENSE.txt"
        "${_src}/app/gui/assets/fonts/JetBrainsMono-OFL.txt"
        "${_out}/Qt-SOURCE.txt"
        "${_out}/THIRD-PARTY-NOTICES.txt"
        DESTINATION "${destination}")
    install(FILES "${_src}/app/gui/assets/icons/LICENSE-Apache-2.0.txt"
        DESTINATION "${destination}"
        RENAME "MaterialSymbols-Apache-2.0.txt")
    install(FILES "${_src}/app/gui/assets/icons/LICENSE-Apache-2.0.txt"
        DESTINATION "${destination}"
        RENAME "OpenSSL-Apache-2.0.txt")
endfunction()
