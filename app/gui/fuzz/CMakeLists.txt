# libFuzzer targets of the wizard 3D models (plan 0074 S2; ADR-0152: linux-fuzz preset only,
# HWIO_BUILD_FUZZERS=ON). Plan 0074 verification: 10 minutes each without findings. The first
# corpus directory receives the new inputs (use a scratch copy), the others are read-only seeds:
#   build/linux-fuzz/app/gui/fuzz/view_spec_fuzz -max_total_time=600 <scratch> \
#       app/gui/fuzz/corpus/view_spec_fuzz
#   build/linux-fuzz/app/gui/fuzz/gltf_model_fuzz -max_total_time=600 -max_len=65536 <scratch> \
#       app/gui/assets/models
# The .glb seed is the real model (Git LFS); no binary corpus is kept here.

hwio_add_fuzzer(gltf_model_fuzz gltf_model_fuzz.cpp)
hwio_apply_target_defaults(gltf_model_fuzz)
target_link_libraries(gltf_model_fuzz PRIVATE hwio_gui_model3d)

hwio_add_fuzzer(view_spec_fuzz view_spec_fuzz.cpp)
hwio_apply_target_defaults(view_spec_fuzz)
target_link_libraries(view_spec_fuzz PRIVATE hwio_gui_model3d)
