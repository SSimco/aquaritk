function(_aqr_generate_translation_catalog output factory)
    set(po_files)
    foreach(po_file IN LISTS ARGN)
        cmake_path(ABSOLUTE_PATH po_file BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
        list(APPEND po_files "${po_file}")
    endforeach()

    cmake_path(GET output PARENT_PATH output_dir)
    add_custom_command(
        OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}"
        COMMAND "$<TARGET_FILE:aqr::catalog_compiler>" "${factory}" "${output}.tmp" ${po_files}
        COMMAND "${CMAKE_COMMAND}" -E rename "${output}.tmp" "${output}"
        DEPENDS "$<TARGET_NAME_IF_EXISTS:aqr_catalog_compiler>" "$<TARGET_FILE:aqr::catalog_compiler>" ${po_files}
        VERBATIM)
endfunction()

function(aqr_add_translations target factory)
    if(NOT factory MATCHES "^[A-Za-z_][A-Za-z0-9_]*$" OR ARGC LESS 3)
        message(FATAL_ERROR "Usage: aqr_add_translations(target factory locale.po ...)")
    endif()

    get_target_property(target_binary_dir "${target}" BINARY_DIR)
    if(NOT target_binary_dir STREQUAL CMAKE_CURRENT_BINARY_DIR)
        message(FATAL_ERROR "Call aqr_add_translations in the directory that defines ${target}.")
    endif()

    set(output "${CMAKE_CURRENT_BINARY_DIR}/aqr_catalogs/${target}/$<CONFIG>/${factory}.cpp")
    _aqr_generate_translation_catalog("${output}" "${factory}" ${ARGN})
    target_sources("${target}" PRIVATE "${output}")
endfunction()
