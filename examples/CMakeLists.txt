if(WIN32)
    add_library(aqr_example_entry_point OBJECT windows_entry_point.c)
    aqr_target_warnings(aqr_example_entry_point)
endif()

function(aqr_add_example target)
    add_executable(${target} WIN32 ${ARGN})
    aqr_target_warnings(${target} API_USER)
    if(WIN32)
        target_link_libraries(${target} PRIVATE aqr_example_entry_point)
    endif()
endfunction()

set(EXAMPLES
    hello
    windows
    title_bar
    monitors
    tray
    layer_shell
    input
    menu_bar
    fields
    localization
    large_list
)
foreach(example IN LISTS EXAMPLES)
    aqr_add_example(${example} ${example}.cpp)
    target_link_libraries(${example} PRIVATE aqr::aqr)
endforeach()
# --8<-- [start:translations]
file(GLOB localization_catalogs CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/localization/*.po")
aqr_add_translations(localization localization_catalog ${localization_catalogs})
# --8<-- [end:translations]

file(GLOB gallery_sources CONFIGURE_DEPENDS gallery/*.cpp)
aqr_add_example(gallery ${gallery_sources})
target_link_libraries(gallery PRIVATE aqr::aqr aqr::inspect)

if(MSVC)
    target_compile_options(gallery PRIVATE /bigobj)
endif()

if(AQR_WITH_SERVO)
    aqr_add_example(servo_web_view servo_web_view.cpp)
    target_link_libraries(servo_web_view PRIVATE aqr::aqr aqr::web_servo)
endif()

if(AQR_WITH_VULKAN)
    aqr_add_example(native_view native_view.cpp)
    target_link_libraries(native_view PRIVATE aqr::aqr Vulkan::cppm)
endif()
