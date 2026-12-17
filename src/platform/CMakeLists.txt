set(platform_sources backend.cpp)
set(platform_private_interfaces)

if(WIN32)
    list(APPEND platform_sources
        windows/backend.cpp
        windows/wake.cpp
        windows/image.cpp
        windows/text_services.cpp
        windows/win32.cpp
        windows/standard_paths.cpp
        windows/settings.cpp
        windows/file_dialogs.cpp
        windows/uia.cpp
        windows/tray.cpp
        windows/notifications.cpp)
    set(platform_libraries
        user32 gdi32 imm32 dwmapi shcore advapi32 ole32 oleaut32 shell32 shlwapi
        bcrypt runtimeobject windowscodecs ninput uiautomationcore uuid)
elseif(UNIX)
    set(platform_private_interfaces unix/xkb.cppm)
    list(APPEND platform_sources
        unix/backend.cpp
        unix/standard_paths.cpp
        unix/wake.cpp
        unix/portal/file_chooser.cpp
        unix/portal/settings.cpp
        unix/atspi/bridge.cpp
        unix/sni/tray.cpp
        unix/notifications/notifications.cpp)
    set(platform_libraries PkgConfig::XkbCommon PkgConfig::SdBus)

    if(AQR_WITH_WAYLAND)
        list(APPEND platform_sources unix/wayland/backend.cpp)
        list(APPEND platform_libraries PkgConfig::WaylandClient PkgConfig::WaylandCursor)
    endif()

    if(AQR_WITH_X11)
        list(APPEND platform_private_interfaces unix/x11/x11.cppm)
        list(APPEND platform_sources
            unix/x11/display.cpp
            unix/x11/window.cpp
            unix/x11/input.cpp
            unix/x11/input_method.cpp
            unix/x11/selection.cpp
            unix/x11/drag.cpp
            unix/x11/presentation.cpp
            unix/x11/desktop.cpp
            unix/x11/xsettings.cpp)
        list(APPEND platform_libraries PkgConfig::X11Xcb PkgConfig::XkbCommonX11 PkgConfig::XcbImdkit)
    endif()
endif()

aqr_add_module(platform
    INTERFACES
        platform.cppm
        window.cppm
        input.cppm
        file_dialog.cppm
        standard_paths.cppm
        settings.cppm
        accessibility.cppm
        tray.cppm
        notification.cppm
        wake.cppm
        wait.cppm
        event_source.cppm
        desktop.cppm
    PRIVATE_INTERFACES
        ${platform_private_interfaces}
    SOURCES
        ${platform_sources}
    PUBLIC
        aqr::core
        aqr::a11y
    PRIVATE
        ${platform_libraries}
)

if(UNIX)
    target_compile_definitions(aqr_platform PRIVATE
        AQR_WITH_WAYLAND=$<BOOL:${AQR_WITH_WAYLAND}>
        AQR_WITH_X11=$<BOOL:${AQR_WITH_X11}>)

    if(AQR_WITH_WAYLAND)
        include("${CMAKE_CURRENT_LIST_DIR}/unix/wayland/Protocols.cmake")
    endif()

    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/aqr_sd_bus.h"
        CONTENT "#include <${AQR_SD_BUS_HEADER}>\n")
    target_include_directories(aqr_platform SYSTEM PRIVATE "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>")
endif()
