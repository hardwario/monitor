# Shaders of the wizard 3D models (plan/features/0074 phase 2, ADR-0497).
#
#   hwio_bake_shaders(<target> PREFIX <resource prefix> FILES <shader>...)
#       Bakes every shader (GLSL 440, stage from the extension .vert / .frag) with the own host tool
#       hwio-shaderbake (tools/shaderbake, Qt's LGPL QShaderBaker) into
#       <current binary dir>/shaders/<name>.qsb at build time and adds the .qsb files to <target>
#       as Qt resources :<prefix>/<name>.qsb. The .qsb files are never committed; the GPLv3 `qsb`
#       tool and qt_add_shaders() are not used. The generated resource objects are not linted.
include_guard(GLOBAL)

function(hwio_bake_shaders target)
    cmake_parse_arguments(PARSE_ARGV 1 _arg "" "PREFIX" "FILES")
    if(NOT _arg_PREFIX OR NOT _arg_FILES)
        message(FATAL_ERROR "hwio_bake_shaders: PREFIX and FILES are required.")
    endif()
    set(_out_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders")
    # Windows: the tool needs the Qt DLLs, which live next to Qt6Core.dll (no RPATH there).
    set(_run "")
    if(WIN32)
        set(_run "${CMAKE_COMMAND}" -E env
            --modify "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" --)
    endif()
    set(_outputs "")
    foreach(_file IN LISTS _arg_FILES)
        cmake_path(ABSOLUTE_PATH _file BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE _source)
        cmake_path(GET _source FILENAME _name)
        set(_output "${_out_dir}/${_name}.qsb")
        add_custom_command(
            OUTPUT "${_output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${_out_dir}"
            COMMAND ${_run} "$<TARGET_FILE:hwio-shaderbake>" "${_source}" "${_output}"
            DEPENDS "${_source}" hwio-shaderbake
            COMMENT "Baking shader ${_name}"
            VERBATIM)
        list(APPEND _outputs "${_output}")
    endforeach()
    set_source_files_properties(${_outputs} PROPERTIES GENERATED TRUE)
    qt_add_resources(${target} "${target}_shaders"
        PREFIX "${_arg_PREFIX}"
        BASE "${_out_dir}"
        FILES ${_outputs}
        OUTPUT_TARGETS _resource_targets)
    hwio_skip_linting(${_resource_targets})
endfunction()
