# Script mode, target hwio_test_libcrypto (cmake/HWioPackaging.cmake, HWIO_TEST_LIBCRYPTO, plan 0041):
# copies HWIO_LIBCRYPTO_FILE into every directory listed in HWIO_DIRS_FILE (one per line).
if(NOT EXISTS "${HWIO_LIBCRYPTO_FILE}")
    message(FATAL_ERROR "HWIO_TEST_LIBCRYPTO does not exist: ${HWIO_LIBCRYPTO_FILE}")
endif()
file(STRINGS "${HWIO_DIRS_FILE}" _dirs)
list(REMOVE_DUPLICATES _dirs)
cmake_path(GET HWIO_LIBCRYPTO_FILE FILENAME _name)
foreach(_dir IN LISTS _dirs)
    file(MAKE_DIRECTORY "${_dir}")
    file(COPY_FILE "${HWIO_LIBCRYPTO_FILE}" "${_dir}/${_name}" ONLY_IF_DIFFERENT)
endforeach()
