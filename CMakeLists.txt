cmake_minimum_required(VERSION 4.5)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()

project(AquariTK VERSION 0.1.0 LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AquariTKPlatform)
include(AquariTKWarnings)

option(AQR_BUILD_TESTS "Build the AquariTK tests" ON)
option(AQR_BUILD_EXAMPLES "Build the AquariTK examples" ON)
set(AQR_LOCALES "" CACHE STRING "Semicolon-separated locale tags to bundle (empty for all locales)")
option(AQR_WITH_VULKAN "Build the Vulkan renderer" ON)
option(AQR_WITH_SOFTWARE_RENDERER "Build the software renderer" ON)
if(NOT AQR_WITH_VULKAN AND NOT AQR_WITH_SOFTWARE_RENDERER)
    message(FATAL_ERROR "Enable at least one renderer.")
endif()

option(AQR_WITH_PNG "Decode PNG images with libpng" ON)
option(AQR_WITH_JPEG "Decode JPEG images with libjpeg-turbo" ON)
option(AQR_WITH_WEBP "Decode WebP images with libwebp" ON)
option(AQR_WITH_GIF "Decode GIF images with giflib" ON)
option(AQR_WITH_SVG "Draw SVG documents with nanosvg" ON)
option(AQR_WITH_SERVO "Build aqr::web_servo with a statically linked Servo engine" OFF)
option(AQR_INSTALL "Generate install rules and a CMake package" ${PROJECT_IS_TOP_LEVEL})
if(AQR_WITH_SERVO AND NOT (LINUX OR MSVC))
    message(FATAL_ERROR "The Servo backend requires Linux, or Windows with MSVC.")
endif()

include(AquariTKDependencies)
add_subdirectory(third_party SYSTEM)
include(AquariTKModule)
include(AquariTKAddTranslations)
include(AquariTKDiagnostics)
include(AquariTKDocs)

if(AQR_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(tools/catalog_compiler)
add_subdirectory(src)

if(AQR_INSTALL)
    include(AquariTKInstall)
endif()

if(AQR_BUILD_TESTS)
    add_subdirectory(tests)
endif()

if(AQR_BUILD_EXAMPLES)
    add_subdirectory(examples)
    add_subdirectory(docs/snippets)
endif()
