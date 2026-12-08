# Plan 0057 (ADR-0395): every use of a target's flash or RAM in libs/device/src goes through
# flashOf() / ramOf(), which return the identified part's range (a family target lists parts of
# different sizes). Fails on a line that reads `<x>.flash`, `<x>->flash`, `<x>.ram` or `<x>->ram`
# (outside comments and string literals) unless it carries the marker `target-range-ok` with its reason (flashOf / ramOf themselves, the
# RTT search range of a console that does not identify the part). Not TargetProfile members and
# therefore ignored: `command.flash` (FlashOptions) and `memory.flash` / `memory.ram`
# (Stm32Memory); designated initializers (`.flash = ...`) do not match.
#   cmake -DHWIO_DEVICE_SRC=<libs/device/src> -P check_target_memory.cmake

if(NOT IS_DIRECTORY "${HWIO_DEVICE_SRC}")
    message(FATAL_ERROR "target_memory_check: HWIO_DEVICE_SRC is not a directory: '${HWIO_DEVICE_SRC}'")
endif()

file(GLOB_RECURSE _sources RELATIVE "${HWIO_DEVICE_SRC}" "${HWIO_DEVICE_SRC}/*.cpp"
    "${HWIO_DEVICE_SRC}/*.h")
list(SORT _sources)
set(_violations 0)
set(_checked 0)
foreach(_file IN LISTS _sources)
    math(EXPR _checked "${_checked} + 1")
    file(READ "${HWIO_DEVICE_SRC}/${_file}" _text)
    # One list element per line: protect the characters CMake lists treat specially.
    string(REPLACE ";" "<semicolon>" _text "${_text}")
    string(REPLACE "[" "<lbracket>" _text "${_text}")
    string(REPLACE "]" "<rbracket>" _text "${_text}")
    string(REPLACE "\\" "<backslash>" _text "${_text}")
    string(REPLACE "\n" ";" _lines "${_text}")
    set(_number 0)
    foreach(_line IN LISTS _lines)
        math(EXPR _number "${_number} + 1")
        if(_line MATCHES "target-range-ok")
            continue()
        endif()
        # String literals and comments ("hwio.flash") are not code.
        string(REGEX REPLACE "\"[^\"]*\"" "\"\"" _scan "${_line}")
        string(REGEX REPLACE "//.*$" "" _scan "${_scan}")
        string(REGEX REPLACE "(command|memory)(\\.|->)(flash|ram)" "" _scan "${_scan}")
        if(_scan MATCHES "[A-Za-z0-9_)>](\\.|->)(flash|ram)([^A-Za-z0-9_(]|$)")
            string(STRIP "${_line}" _shown)
            message(SEND_ERROR "${_file}:${_number}: uses a target's flash / RAM directly (use flashOf() / ramOf(), ADR-0395): ${_shown}")
            math(EXPR _violations "${_violations} + 1")
        endif()
    endforeach()
endforeach()

if(_violations GREATER 0)
    message(FATAL_ERROR "target_memory_check: ${_violations} problem(s)")
endif()
message(STATUS "target_memory_check: ${_checked} files OK")
