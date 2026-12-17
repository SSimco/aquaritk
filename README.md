# AquariTK

[![CI](https://github.com/SSimco/aquaritk/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/SSimco/aquaritk/actions/workflows/ci.yml)
[![Docs](https://github.com/SSimco/aquaritk/actions/workflows/docs.yml/badge.svg?branch=main)](https://github.com/SSimco/aquaritk/actions/workflows/docs.yml)

AquariTK is a retained-mode GUI toolkit for C++23 desktop applications, built with C++ modules.
Compose windows from widgets, and use signals to update the interface as your application's state
changes. It runs on Wayland, X11 and Windows, with Vulkan or software rendering.

## Hello, world

```cpp
import aqr;

int main(int, char**) {
    const auto shown =
        aqr::window(aqr::label("Hello, world!"))
            .title("Hello")
            .size(aqr::size{400, 200});
    return aqr::run(shown);
}
```

The [gallery](examples/gallery/) shows the controls, graphics, animation and theming, and the
other [examples](examples/) show one feature each:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/pages/images/gallery/graphics-and-animation-dark.png">
  <img alt="AquariTK gallery showing icons, paths, gradients, and images" src="docs/pages/images/gallery/graphics-and-animation.png">
</picture>

## Documentation

Read the documentation at [ssimco.github.io/aquaritk](https://ssimco.github.io/aquaritk/), or
browse its pages in this repository:

- [Tutorial](docs/pages/tutorial/index.md)
- [How-to guides](docs/pages/how-to/index.md), including
  [Use AquariTK in a CMake project](docs/pages/how-to/use-in-cmake-project.md)
- [Explanation](docs/pages/explanation/index.md)
- [Reference](docs/pages/reference/index.md), including [build options](docs/pages/reference/build-options.md)

## Build from source

Use CMake 4.5 or newer, Ninja 1.11 or newer, and a C++23 toolchain that supports
`import std;`. For Clang builds, install the matching `clang-scan-deps` tool.
For compatible compiler and standard library combinations, see the
[CMake guide to C++ modules](https://cmake.org/cmake/help/v4.5/manual/cmake-cxxmodules.7.html#import-std-support).

From a Git checkout of AquariTK, initialize the submodules before configuring.

```sh
git submodule update --init --recursive
```

### Linux and FreeBSD

Install `pkg-config` and the development packages for FreeType, HarfBuzz,
libunibreak, Fontconfig, libxkbcommon, and an sd-bus provider (`libsystemd`,
`libelogind`, or `basu`). The default build also needs Wayland client and cursor
libraries, `wayland-protocols`, `wayland-scanner`, XCB and its extensions,
`xkbcommon-x11`, `xcb-imdkit`, Vulkan-Headers, libpng, libjpeg-turbo, libwebp,
giflib, and Catch2 3. For the exact XCB modules and other package checks, see
[UnixDependencies.cmake](cmake/platforms/UnixDependencies.cmake) and
[AquariTKDependencies.cmake](cmake/AquariTKDependencies.cmake).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build
./build/examples/hello
./build/examples/gallery
```

### Windows

Run the following from an x64 Visual Studio Developer PowerShell with `VCPKG_ROOT`
set to your vcpkg checkout. The `x64-windows-static-md` triplet builds static
dependency libraries with the dynamic MSVC runtime. See the [dependency manifest](cmake/windows/vcpkg.json)
and the
[vcpkg Windows triplet documentation](https://learn.microsoft.com/en-us/vcpkg/users/platforms/windows#triplets).

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  "-DVCPKG_MANIFEST_DIR=$PWD/cmake/windows" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static-md
cmake --build build
.\build\examples\hello.exe
.\build\examples\gallery.exe
```

Run the tests with `ctest --test-dir build --output-on-failure`. Some platform tests use a running
desktop session, Xvfb, or `dbus-daemon`. The other options and targets, including the
documentation site, are listed in [Build options](docs/pages/reference/build-options.md).

## License

AquariTK is released under the [Apache License 2.0](LICENSE). See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for third-party license information.
