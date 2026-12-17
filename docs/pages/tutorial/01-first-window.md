# 1. A first window

In this step you set up a project and open a window that shows one line of text.

## The project

Create a folder with two files. `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 4.5)
set(CMAKE_CXX_STANDARD 23)
project(tasks LANGUAGES C CXX)

find_package(AquariTK 0.1 REQUIRED)
add_executable(tasks WIN32 main.cpp)
target_link_libraries(tasks PRIVATE aqr::aqr)
```

Linking `aqr::aqr` is all the setup the library needs. `WIN32` makes a windowed application on
Windows and has no effect elsewhere.

And `main.cpp`:

```cpp
import aqr;

--8<-- "docs/snippets/tutorial/step1.cpp:main"
```

## What the code does

- `import aqr;` brings in the whole public API. It's a C++ module, so there are no headers to
  include.
- [`aqr::label`](../api/widgets/label.md#label) creates an element that shows text. Elements are the building blocks of every
  interface.
- [`aqr::window(content)`](../api/widgets/window.md#window) describes a window around that element. The calls after it, [`.title()`](../api/widgets/window.md#window.title) and
  [`.size()`](../api/widgets/window.md#window.size), each return the window with one more setting applied. Most AquariTK types are
  configured this way.
- [`aqr::run`](../api/widgets/app.md#run) opens the window and runs the event loop until it's closed. Its return value is the
  process exit code.

## Build and run

```sh
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/path/to/aquaritk
cmake --build build
./build/tasks
```

A window titled "Tasks" opens and shows "Nothing to do yet." Next, you'll make it respond to input.

[Next: State](02-state.md){ .md-button }
