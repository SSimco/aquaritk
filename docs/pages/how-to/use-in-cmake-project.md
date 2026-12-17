# Use AquariTK in a CMake project

AquariTK's public API is a set of C++ modules, so your project needs:

- CMake 4.5 or newer and the Ninja generator.
- A C++23 toolchain that supports `import std;`. With Clang, also install the matching
  `clang-scan-deps`.
- If you use an installed copy, the same C++ standard library that built it: libstdc++ or libc++.
  Otherwise your program fails to link.

Whichever way you add AquariTK, link the `aqr::aqr` target. It carries the module interfaces and
the compiler flags they need, so you don't need any other setup.

## Use an installed copy

Build AquariTK and install it into a prefix:

```sh
cmake -S aquaritk -B aquaritk/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build aquaritk/build
cmake --install aquaritk/build --prefix /path/to/prefix
```

Then find it from your project:

```cmake
cmake_minimum_required(VERSION 4.5)
set(CMAKE_CXX_STANDARD 23)
project(app LANGUAGES C CXX)

find_package(AquariTK 0.1 REQUIRED)
add_executable(app WIN32 main.cpp)
target_link_libraries(app PRIVATE aqr::aqr)
```

Configure your project with `-DCMAKE_PREFIX_PATH=/path/to/prefix`.

Your project needs the same system libraries as AquariTK's build, except the Wayland protocol
tools and Vulkan-Headers.

## Build it as part of your project

With the source in a subfolder, for example a Git submodule:

```cmake
add_subdirectory(third_party/aquaritk)
target_link_libraries(app PRIVATE aqr::aqr)
```

Initialize AquariTK's own submodules too (`git submodule update --init --recursive`).

## Fetch it at configure time

`FetchContent` with `FIND_PACKAGE_ARGS` uses an installed AquariTK when `find_package` finds one,
and downloads and builds it otherwise:

```cmake
include(FetchContent)
FetchContent_Declare(AquariTK
    GIT_REPOSITORY <AquariTK repository URL>
    GIT_TAG <release tag or commit>
    GIT_SUBMODULES_RECURSE TRUE
    FIND_PACKAGE_ARGS 0.1)
FetchContent_MakeAvailable(AquariTK)

target_link_libraries(app PRIVATE aqr::aqr)
```

## Turn off what you don't need

When AquariTK is built as part of your project, set its options before adding it. For example,
this skips its tests and examples and builds only the software renderer:

```cmake
set(AQR_BUILD_TESTS OFF)
set(AQR_BUILD_EXAMPLES OFF)
set(AQR_WITH_VULKAN OFF)
```

All options are listed in [Build options](../reference/build-options.md).

## Add translations

`aqr_add_translations()` is available after either way of adding AquariTK. See
[Translate your application](translate-your-app.md).
