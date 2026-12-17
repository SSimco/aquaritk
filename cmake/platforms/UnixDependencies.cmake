find_package(PkgConfig REQUIRED)

pkg_check_modules(XkbCommon REQUIRED IMPORTED_TARGET xkbcommon)

if(AQR_WITH_WAYLAND)
    pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
    pkg_check_modules(WaylandCursor REQUIRED IMPORTED_TARGET wayland-cursor)
    if(NOT AQR_PACKAGE_CONFIG)
        pkg_check_modules(WaylandProtocols REQUIRED wayland-protocols)
        pkg_get_variable(AQR_WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
        find_program(AQR_WAYLAND_SCANNER wayland-scanner REQUIRED)
    endif()
endif()

if(AQR_WITH_X11)
    pkg_check_modules(X11Xcb REQUIRED IMPORTED_TARGET
        xcb xcb-icccm xcb-cursor xcb-xkb xcb-randr xcb-xinerama xcb-xinput xcb-shape xcb-xfixes xcb-shm xcb-present)
    pkg_check_modules(XkbCommonX11 REQUIRED IMPORTED_TARGET xkbcommon-x11)
    pkg_check_modules(XcbImdkit REQUIRED IMPORTED_TARGET xcb-imdkit)
endif()

pkg_search_module(SdBus REQUIRED IMPORTED_TARGET libsystemd libelogind basu)
if(SdBus_MODULE_NAME STREQUAL "basu")
    set(AQR_SD_BUS_HEADER "basu/sd-bus.h")
else()
    set(AQR_SD_BUS_HEADER "systemd/sd-bus.h")
endif()

if(NOT AQR_PACKAGE_CONFIG)
    message(STATUS "Using sd-bus from ${SdBus_MODULE_NAME}")
endif()

pkg_check_modules(Fontconfig REQUIRED IMPORTED_TARGET fontconfig)

if(AQR_WITH_VULKAN AND NOT AQR_PACKAGE_CONFIG)
    find_package(VulkanHeaders REQUIRED)
    get_target_property(AQR_VULKAN_INCLUDE_DIR Vulkan::Headers INTERFACE_INCLUDE_DIRECTORIES)
    set(AQR_VULKAN_LIBRARY Vulkan::Headers ${CMAKE_DL_LIBS})
endif()

pkg_check_modules(HarfBuzz REQUIRED IMPORTED_TARGET harfbuzz)
pkg_check_modules(FreeType REQUIRED IMPORTED_TARGET freetype2)
pkg_check_modules(Unibreak REQUIRED IMPORTED_TARGET libunibreak)
aqr_dependency(harfbuzz PkgConfig::HarfBuzz)
aqr_dependency(freetype PkgConfig::FreeType)
aqr_dependency(unibreak PkgConfig::Unibreak)

if(AQR_WITH_PNG)
    pkg_check_modules(LibPng REQUIRED IMPORTED_TARGET libpng)
    aqr_dependency(png PkgConfig::LibPng)
endif()

if(AQR_WITH_JPEG)
    pkg_check_modules(TurboJpeg REQUIRED IMPORTED_TARGET libturbojpeg)
    aqr_dependency(turbojpeg PkgConfig::TurboJpeg)
endif()

if(AQR_WITH_WEBP)
    pkg_check_modules(WebPDemux REQUIRED IMPORTED_TARGET libwebpdemux)
    aqr_dependency(webpdemux PkgConfig::WebPDemux)
endif()
