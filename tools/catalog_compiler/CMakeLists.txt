if(CMAKE_CROSSCOMPILING AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    find_program(AQR_HOST_CXX NAMES clang++ g++ c++ NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    set(compiler_source "${CMAKE_CURRENT_SOURCE_DIR}/catalog_compiler.cpp")
    set(compiler_executable "${CMAKE_CURRENT_BINARY_DIR}/aqr_catalog_compiler_host")
    add_custom_command(
        OUTPUT "${compiler_executable}"
        COMMAND "${AQR_HOST_CXX}" -std=c++23 "${compiler_source}" -o "${compiler_executable}"
        DEPENDS "${compiler_source}" "${AQR_HOST_CXX}"
        VERBATIM)
    add_custom_target(aqr_catalog_compiler DEPENDS "${compiler_executable}")
    add_executable(aqr::catalog_compiler IMPORTED GLOBAL)
    set_target_properties(aqr::catalog_compiler PROPERTIES IMPORTED_LOCATION "${compiler_executable}")
else()
    add_executable(aqr_catalog_compiler EXCLUDE_FROM_ALL catalog_compiler.cpp)
    set_target_properties(aqr_catalog_compiler PROPERTIES EXPORT_NAME catalog_compiler)
    aqr_target_warnings(aqr_catalog_compiler)
    add_executable(aqr::catalog_compiler ALIAS aqr_catalog_compiler)
endif()
