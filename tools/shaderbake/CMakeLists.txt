# hwio-shaderbake - the build-time shader baker (plan/features/0074, ADR-0497): links the LGPL
# QShaderBaker of Qt Shader Tools (Qt6::ShaderToolsPrivate); cmake/HWioShaders.cmake runs it.
# A host tool: never installed or shipped, and not instrumented (a sanitizer or coverage runtime
# in a tool that runs during the build would only make the build fail or leave profiles behind).

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui ShaderTools)
# Qt 6.8 defines the private targets in the module packages; Qt 6.9+ has separate *Private packages.
# The private API is used deliberately (ADR-0497): no CMake warning about it.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
if(NOT TARGET Qt6::ShaderToolsPrivate)
    find_package(Qt6 REQUIRED COMPONENTS ShaderToolsPrivate)
endif()

add_executable(hwio-shaderbake main.cpp)
hwio_apply_target_defaults(hwio-shaderbake)
target_link_libraries(hwio-shaderbake PRIVATE Qt6::Core Qt6::Gui Qt6::ShaderTools Qt6::ShaderToolsPrivate)
if(HWIO_SANITIZERS)
    target_compile_options(hwio-shaderbake PRIVATE -fno-sanitize=all)
    target_link_options(hwio-shaderbake PRIVATE -fno-sanitize=all)
endif()
if(HWIO_COVERAGE)
    target_compile_options(hwio-shaderbake PRIVATE -fno-profile-instr-generate -fno-coverage-mapping)
    target_link_options(hwio-shaderbake PRIVATE -fno-profile-instr-generate)
endif()
