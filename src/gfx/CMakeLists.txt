set(gfx_sources dispatch.cpp)
set(gfx_private_interfaces backend.cppm)
set(gfx_libraries)
if(AQR_WITH_VULKAN)
    list(APPEND gfx_sources vulkan/renderer.cpp)
    list(APPEND gfx_private_interfaces vulkan/wsi.cppm)
    list(APPEND gfx_libraries "$<BUILD_INTERFACE:Vulkan::cppm>" "$<BUILD_INTERFACE:aqr_vma_module>" ${CMAKE_DL_LIBS})

    if(WIN32)
        list(APPEND gfx_sources vulkan/win32/wsi.cpp)
    elseif(UNIX)
        list(APPEND gfx_sources vulkan/unix/wsi.cpp)
        if(AQR_WITH_WAYLAND)
            list(APPEND gfx_sources vulkan/wayland/wsi.cpp)
        endif()
        if(AQR_WITH_X11)
            list(APPEND gfx_sources vulkan/xcb/wsi.cpp)
        endif()
    endif()
endif()
if(AQR_WITH_SOFTWARE_RENDERER)
    list(APPEND gfx_sources software/renderer.cpp)
    list(APPEND gfx_private_interfaces software/kernels.cppm)
endif()

aqr_add_module(gfx
    INTERFACES gfx.cppm device.cppm outline.cppm external_image.cppm canvas.cppm
    PRIVATE_INTERFACES ${gfx_private_interfaces}
    SOURCES ${gfx_sources}
    PUBLIC aqr::core aqr::platform aqr::text aqr::image
    PRIVATE ${gfx_libraries}
)
target_compile_definitions(aqr_gfx PRIVATE
    AQR_WITH_VULKAN=$<BOOL:${AQR_WITH_VULKAN}>
    AQR_WITH_SOFTWARE_RENDERER=$<BOOL:${AQR_WITH_SOFTWARE_RENDERER}>)
if(AQR_WITH_SOFTWARE_RENDERER AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i.86)$")
    target_sources(aqr_gfx PRIVATE software/avx2.cpp)
    if(MSVC)
        set_source_files_properties(software/avx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(software/avx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-ffp-contract=off;-fno-lto")
    endif()
    target_compile_definitions(aqr_gfx PRIVATE AQR_HAVE_AVX2=1)
endif()
