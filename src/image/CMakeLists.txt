set(image_sources decode.cpp svg.cpp loading.cpp)
set(image_libraries)
if(AQR_WITH_PNG)
    list(APPEND image_sources png.cpp)
    list(APPEND image_libraries aqr_deps::png)
endif()
if(AQR_WITH_JPEG)
    list(APPEND image_sources jpeg.cpp)
    list(APPEND image_libraries aqr_deps::turbojpeg)
endif()
if(AQR_WITH_WEBP)
    list(APPEND image_sources webp.cpp)
    list(APPEND image_libraries aqr_deps::webpdemux)
endif()
if(AQR_WITH_GIF)
    list(APPEND image_sources gif.cpp)
    list(APPEND image_libraries GIF::GIF)
endif()
if(AQR_WITH_SVG)
    list(APPEND image_sources nanosvg.c)
endif()

aqr_add_module(image
    INTERFACES
        image.cppm
        pixels.cppm
        decode.cppm
        svg.cppm
        loading.cppm
        content.cppm
    SOURCES
        ${image_sources}
    PUBLIC
        aqr::core
    PRIVATE
        ${image_libraries}
)

if(AQR_WITH_SVG)
    target_include_directories(aqr_image SYSTEM PRIVATE "$<BUILD_INTERFACE:${AQR_THIRD_PARTY_SOURCE_DIR}/nanosvg/src>")
endif()

set_source_files_properties(decode.cpp PROPERTIES COMPILE_DEFINITIONS
    "AQR_WITH_PNG=$<BOOL:${AQR_WITH_PNG}>;AQR_WITH_JPEG=$<BOOL:${AQR_WITH_JPEG}>;AQR_WITH_WEBP=$<BOOL:${AQR_WITH_WEBP}>;AQR_WITH_GIF=$<BOOL:${AQR_WITH_GIF}>")
set_source_files_properties(svg.cpp PROPERTIES COMPILE_DEFINITIONS "AQR_WITH_SVG=$<BOOL:${AQR_WITH_SVG}>")
