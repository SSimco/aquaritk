function(aqr_add_module name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "INTERFACES;PRIVATE_INTERFACES;SOURCES;PUBLIC;PRIVATE")

    add_library(aqr_${name})
    add_library(aqr::${name} ALIAS aqr_${name})
    set_target_properties(aqr_${name} PROPERTIES EXPORT_NAME ${name})
    set_property(GLOBAL APPEND PROPERTY AQR_MODULE_TARGETS aqr_${name})

    target_sources(aqr_${name}
        PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${PROJECT_SOURCE_DIR}/src" FILES ${ARG_INTERFACES}
        PRIVATE ${ARG_SOURCES})
    if(ARG_PRIVATE_INTERFACES)
        target_sources(aqr_${name} PRIVATE
            FILE_SET private_modules TYPE CXX_MODULES FILES ${ARG_PRIVATE_INTERFACES})
    endif()
    target_compile_features(aqr_${name} PUBLIC cxx_std_23)
    target_compile_options(aqr_${name} PUBLIC ${AQR_MODULE_COMPILE_OPTIONS})
    target_link_libraries(aqr_${name} PUBLIC ${ARG_PUBLIC} PRIVATE ${ARG_PRIVATE})
    aqr_target_warnings(aqr_${name})
endfunction()
