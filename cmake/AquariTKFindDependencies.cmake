function(aqr_dependency name)
    add_library(aqr_deps::${name} INTERFACE IMPORTED)
    target_link_libraries(aqr_deps::${name} INTERFACE ${ARGN})
endfunction()

include("${AQR_PLATFORM_DEPENDENCIES}")

if(AQR_WITH_GIF)
    find_package(GIF 5.1 REQUIRED)
endif()
