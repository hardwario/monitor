# libFuzzer targets of the wizard 3D models (plan 0074 S2; ADR-0152: linux-fuzz preset only,
# HWIO_BUILD_FUZZERS=ON). Plan 0074 verification: 10 minutes each without findings. The first
# corpus directory receives the new inputs (use a scratch copy), the others are read-only seeds:
#   build/linux-fuzz/app/gui/fuzz/view_spec_fuzz -max_total_time=600 <scratch> \
#       app/gui/fuzz/corpus/view_spec_fuzz
#   build/linux-fuzz/app/gui/fuzz/gltf_model_fuzz -max_total_time=600 -max_len=65536 <scratch> \
#       build/linux-fuzz/app/gui/fuzz/corpus/gltf_model_fuzz
# The .glb seeds are small valid models written by the build (gltf_model_seeds, which fails on a seed
# that the loader rejects); no binary corpus is kept here. The real model is no seed: libFuzzer cuts
# its 575 KB to -max_len, which leaves an invalid file.

hwio_add_fuzzer(gltf_model_fuzz gltf_model_fuzz.cpp)
hwio_apply_target_defaults(gltf_model_fuzz)
target_link_libraries(gltf_model_fuzz PRIVATE hwio_gui_model3d)

add_executable(gltf_model_seeds gltf_model_seeds.cpp ../tests/model3d/glb_seeds.h)
hwio_apply_target_defaults(gltf_model_seeds)
# "model3d/glb_seeds.h", next to the loader's "model3d/gltf_model.h" of hwio_gui_model3d.
target_include_directories(gltf_model_seeds PRIVATE "${PROJECT_SOURCE_DIR}/app/gui/tests")
target_link_libraries(gltf_model_seeds PRIVATE hwio_gui_model3d)
set(_gltf_seed_stamp "${CMAKE_CURRENT_BINARY_DIR}/gltf_model_seeds.stamp")
add_custom_command(OUTPUT "${_gltf_seed_stamp}"
    COMMAND gltf_model_seeds "${CMAKE_CURRENT_BINARY_DIR}/corpus/gltf_model_fuzz"
    COMMAND "${CMAKE_COMMAND}" -E touch "${_gltf_seed_stamp}"
    DEPENDS gltf_model_seeds
    COMMENT "Writing the seed models of gltf_model_fuzz"
    VERBATIM)
add_custom_target(gltf_model_fuzz_corpus DEPENDS "${_gltf_seed_stamp}")
add_dependencies(gltf_model_fuzz gltf_model_fuzz_corpus) # the linux-fuzz build preset names only it

hwio_add_fuzzer(view_spec_fuzz view_spec_fuzz.cpp)
hwio_apply_target_defaults(view_spec_fuzz)
target_link_libraries(view_spec_fuzz PRIVATE hwio_gui_model3d)
