find_package(Catch2 3 REQUIRED)
include(Catch)

set(AQR_TEST_SOURCES
    a11y_test.cpp
    accessibility_test.cpp
    adaptive_test.cpp
    containers_test.cpp
    core_test.cpp
    decoration_test.cpp
    desktop_test.cpp
    direction_test.cpp
    dock_test.cpp
    dynamic_test.cpp
    each_test.cpp
    fields_test.cpp
    file_dialog_test.cpp
    focus_test.cpp
    grid_view_test.cpp
    gfx_test.cpp
    aqr_test.cpp
    image_test.cpp
    inherited_test.cpp
    i18n_test.cpp
    input_test.cpp
    inspect_test.cpp
    layout_test.cpp
    links_test.cpp
    list_model_test.cpp
    list_test.cpp
    log_test.cpp
    navigation_test.cpp
    password_input_test.cpp
    platform_test.cpp
    public_api_test.cpp
    scroll_test.cpp
    slider_test.cpp
    standard_paths_test.cpp
    table_test.cpp
    text_input_test.cpp
    text_test.cpp
    transition_test.cpp
    tray_test.cpp
    web_view_test.cpp
    widget_node_test.cpp
    widgets_test.cpp
    window_widgets_test.cpp)

if(UNIX)
    list(APPEND AQR_TEST_SOURCES
        platform/atspi_test.cpp platform/unix_test.cpp platform/notifications_test.cpp platform/sni_test.cpp
        harness/posix.cpp)

    if(LINUX)
        list(APPEND AQR_TEST_SOURCES platform/dmabuf_test.cpp)
    endif()

    if(AQR_WITH_WAYLAND)
        list(APPEND AQR_TEST_SOURCES platform/wayland_test.cpp)
    endif()

    if(AQR_WITH_X11)
        list(APPEND AQR_TEST_SOURCES platform/x11_test.cpp)
    endif()
else()
    list(APPEND AQR_TEST_SOURCES platform/win32_test.cpp platform/uia_test.cpp harness/windows.cpp)
endif()

if(AQR_WITH_SERVO)
    list(APPEND AQR_TEST_SOURCES platform/servo_test.cpp)
endif()

if(AQR_WITH_SOFTWARE_RENDERER)
    list(APPEND AQR_TEST_SOURCES software_test.cpp)
endif()

add_executable(aqr_tests ${AQR_TEST_SOURCES})
aqr_target_warnings(aqr_tests API_USER)
aqr_add_translations(aqr_tests i18n_test_catalog data/translations/de.po data/translations/fr.po)

if(AQR_WITH_SERVO)
    target_link_libraries(aqr_tests PRIVATE aqr::web_servo)
endif()

if(MSVC)
    target_compile_options(aqr_tests PRIVATE /bigobj)
endif()

if(WIN32)
    target_link_libraries(aqr_tests PRIVATE ole32 oleaut32 shell32 uiautomationcore)
endif()

if(UNIX)
    target_link_libraries(aqr_tests PRIVATE PkgConfig::SdBus)
    target_include_directories(aqr_tests SYSTEM PRIVATE "${CMAKE_BINARY_DIR}/src/platform")
endif()

if(UNIX AND AQR_WITH_X11)
    target_link_libraries(aqr_tests PRIVATE PkgConfig::X11Xcb)
endif()

target_include_directories(aqr_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(aqr_tests PRIVATE aqr::aqr aqr::inspect Catch2::Catch2WithMain)
if(UNIX)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME modules.visibility
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/module_visibility.py" "${CMAKE_BINARY_DIR}")
    endif()
endif()
set_source_files_properties(platform/x11_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "AQR_WITH_SOFTWARE_RENDERER=$<BOOL:${AQR_WITH_SOFTWARE_RENDERER}>")
set_source_files_properties(platform_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "AQR_WITH_WAYLAND=$<BOOL:${AQR_WITH_WAYLAND}>;AQR_WITH_X11=$<BOOL:${AQR_WITH_X11}>")
set_source_files_properties(image_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "AQR_WITH_PNG=$<BOOL:${AQR_WITH_PNG}>;AQR_WITH_JPEG=$<BOOL:${AQR_WITH_JPEG}>;AQR_WITH_WEBP=$<BOOL:${AQR_WITH_WEBP}>;AQR_WITH_GIF=$<BOOL:${AQR_WITH_GIF}>;AQR_WITH_SVG=$<BOOL:${AQR_WITH_SVG}>")

set(AQR_TEST_DISCOVERY DISCOVERY_MODE PRE_TEST WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/data")
set(AQR_TEST_DEFAULT_PROPERTIES)
if(NOT AQR_WITH_VULKAN)
    set(AQR_TEST_DEFAULT_PROPERTIES ENVIRONMENT "AQR_TEST_RENDERER=software")
endif()
catch_discover_tests(aqr_tests TEST_SPEC "~[display]" ${AQR_TEST_DISCOVERY}
    PROPERTIES ${AQR_TEST_DEFAULT_PROPERTIES})
catch_discover_tests(aqr_tests TEST_SPEC "[display]~[backend]" ${AQR_TEST_DISCOVERY}
    PROPERTIES ${AQR_TEST_DEFAULT_PROPERTIES} RESOURCE_LOCK display)
catch_discover_tests(aqr_tests TEST_SPEC "[backend]" ${AQR_TEST_DISCOVERY}
    PROPERTIES ${AQR_TEST_DEFAULT_PROPERTIES} RESOURCE_LOCK display TIMEOUT 15)

if(AQR_WITH_SOFTWARE_RENDERER)
    catch_discover_tests(aqr_tests TEST_SPEC "gfx.popup" ${AQR_TEST_DISCOVERY}
        TEST_PREFIX "software." PROPERTIES ENVIRONMENT "AQR_TEST_RENDERER=software" RESOURCE_LOCK display)
    add_test(NAME software.no_vulkan_device COMMAND aqr_tests "software.device_fallback")
    set_tests_properties(software.no_vulkan_device PROPERTIES
        ENVIRONMENT "AQR_TEST_NO_VULKAN=1;VK_DRIVER_FILES=/nonexistent/aqr-vulkan-driver.json;VK_ICD_FILENAMES=/nonexistent/aqr-vulkan-driver.json")
    catch_discover_tests(aqr_tests TEST_SPEC "[gfx]~[vulkan]~[presentation]" ${AQR_TEST_DISCOVERY}
        TEST_PREFIX "software." PROPERTIES ENVIRONMENT "AQR_TEST_RENDERER=software")
endif()

add_test(NAME platform.invalid_backend_environment COMMAND aqr_tests "platform.backend_environment")
set_tests_properties(platform.invalid_backend_environment PROPERTIES
    ENVIRONMENT "AQR_BACKEND=invalid;AQR_TEST_INVALID_BACKEND=1")
