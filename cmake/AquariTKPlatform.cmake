if(NOT WIN32 AND NOT LINUX AND NOT CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
    message(FATAL_ERROR "Target platform '${CMAKE_SYSTEM_NAME}' is unsupported.")
endif()

if(WIN32)
    if(MSVC)
        set(AQR_MODULE_COMPILE_OPTIONS /utf-8)
    endif()
    set(AQR_VULKAN_PLATFORM_DEFINITIONS VK_USE_PLATFORM_WIN32_KHR)
    set(AQR_PLATFORM_DEPENDENCIES "${CMAKE_CURRENT_LIST_DIR}/platforms/WindowsDependencies.cmake")
    return()
endif()

option(AQR_WITH_WAYLAND "Build the Wayland display backend" ON)
option(AQR_WITH_X11 "Build the X11 display backend" ON)
if(NOT AQR_WITH_WAYLAND AND NOT AQR_WITH_X11)
    message(FATAL_ERROR "Enable at least one display backend.")
endif()


set(AQR_MODULE_COMPILE_OPTIONS -pthread)
set(AQR_PLATFORM_DEPENDENCIES "${CMAKE_CURRENT_LIST_DIR}/platforms/UnixDependencies.cmake")

set(AQR_VULKAN_PLATFORM_DEFINITIONS)
if(AQR_WITH_WAYLAND)
    list(APPEND AQR_VULKAN_PLATFORM_DEFINITIONS VK_USE_PLATFORM_WAYLAND_KHR)
endif()

if(AQR_WITH_X11)
    list(APPEND AQR_VULKAN_PLATFORM_DEFINITIONS VK_USE_PLATFORM_XCB_KHR)
endif()
