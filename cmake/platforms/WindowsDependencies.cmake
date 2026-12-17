if(AQR_WITH_VULKAN AND NOT AQR_PACKAGE_CONFIG)
    find_package(VulkanHeaders REQUIRED)
    get_target_property(AQR_VULKAN_INCLUDE_DIR Vulkan::Headers INTERFACE_INCLUDE_DIRECTORIES)
    set(AQR_VULKAN_LIBRARY Vulkan::Headers ${CMAKE_DL_LIBS})
endif()

if(VCPKG_MANIFEST_MODE)
    find_package(Freetype REQUIRED)
else()
    find_package(freetype CONFIG REQUIRED)
endif()
aqr_dependency(freetype Freetype::Freetype)

if(VCPKG_MANIFEST_MODE)
    find_package(harfbuzz CONFIG REQUIRED)
    aqr_dependency(harfbuzz harfbuzz::harfbuzz)
    find_package(libunibreak CONFIG REQUIRED)
    aqr_dependency(unibreak libunibreak::libunibreak)
else()
    # HarfBuzz's installed CMake package names an incorrect include directory.
    find_path(AQR_HARFBUZZ_INCLUDE_DIR hb.h PATH_SUFFIXES harfbuzz REQUIRED)
    find_library(AQR_HARFBUZZ_LIBRARY harfbuzz REQUIRED)
    aqr_dependency(harfbuzz "${AQR_HARFBUZZ_LIBRARY}" Freetype::Freetype)
    target_include_directories(aqr_deps::harfbuzz SYSTEM INTERFACE "${AQR_HARFBUZZ_INCLUDE_DIR}")

    # libunibreak builds with autotools, which leaves no CMake package.
    find_path(AQR_UNIBREAK_INCLUDE_DIR linebreak.h REQUIRED)
    find_library(AQR_UNIBREAK_LIBRARY unibreak REQUIRED)
    aqr_dependency(unibreak "${AQR_UNIBREAK_LIBRARY}")
    target_include_directories(aqr_deps::unibreak SYSTEM INTERFACE "${AQR_UNIBREAK_INCLUDE_DIR}")
endif()

if(AQR_WITH_PNG)
    # The libpng CMake package also requires zlib.
    set(ZLIB_USE_STATIC_LIBS ON)
    find_package(PNG CONFIG REQUIRED)
    aqr_dependency(png PNG::png_static)
endif()

if(AQR_WITH_JPEG)
    find_package(libjpeg-turbo CONFIG REQUIRED)
    aqr_dependency(turbojpeg libjpeg-turbo::turbojpeg-static)
endif()

if(AQR_WITH_WEBP)
    find_package(WebP CONFIG REQUIRED)
    aqr_dependency(webpdemux WebP::webpdemux)
endif()
