# Tutorial

This tutorial builds a small task list, one feature at a time. By the end you will have used the
parts of AquariTK that almost every application needs:

- windows and labels
- signals, the values the interface reacts to
- text input, buttons, and row and column layout
- a list backed by a [`list_model`](../api/widgets/list_model.md#list_model)
- conditional content with an animated transition, and a dark theme

Each step is a complete program. Its source is in `docs/snippets/tutorial/` in the AquariTK
repository, and it builds with the examples as `doc_tutorial_step1` to `doc_tutorial_step5`. So
if you get stuck, you can run the step and compare.

## Before you start

You need a C++23 compiler that supports `import std;`, CMake 4.5 or newer, Ninja, and AquariTK
installed or available as a source checkout. [Use AquariTK in a CMake project](../how-to/use-in-cmake-project.md)
covers the ways to add it to a build. The first step below uses `find_package`.

## Steps

1. [A first window](01-first-window.md)
2. [State](02-state.md)
3. [Input and layout](03-input-and-layout.md)
4. [A list](04-a-list.md)
5. [Polish](05-polish.md)
