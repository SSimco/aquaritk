aqr_add_module(i18n
    INTERFACES
        i18n.cppm
        gettext.cppm
    PUBLIC
        aqr::core
)

file(GLOB library_catalogs CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/translations/aqr/*.po")
set(control_catalog "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/control_catalog.cpp")
_aqr_generate_translation_catalog("${control_catalog}" --library ${library_catalogs})
add_custom_target(aqr_update_catalogs DEPENDS "${control_catalog}")
add_dependencies(aqr_i18n aqr_update_catalogs)
target_sources(aqr_i18n PRIVATE "${control_catalog}")

add_custom_target(aqr_check_catalogs
    COMMAND "${CMAKE_COMMAND}"
            "-DCOMPILER=$<TARGET_FILE:aqr::catalog_compiler>"
            "-DCHECK_DIR=${CMAKE_CURRENT_BINARY_DIR}/catalog_check/$<CONFIG>"
            -P "${PROJECT_SOURCE_DIR}/cmake/AquariTKTranslations.cmake"
    VERBATIM)
add_dependencies(aqr_check_catalogs aqr_update_catalogs)
