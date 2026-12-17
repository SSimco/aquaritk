# Embed native rendering

[`native_view`](../api/widgets/native_view.md#native_view) reserves an area of a window for your own renderer, such as a game engine, a video
player, or a 3D viewport. AquariTK lays the area out like any other element and gives you a native
surface to draw into, with whatever graphics API you use.

The code in this guide comes from [`docs/snippets/how-to/native_view.cpp`](#full-program). It doesn't draw
anything: each callback shows in a label what it received, and a comment marks where your
renderer's call goes. For a complete renderer, see `examples/native_view.cpp`, which draws with
Vulkan on its own thread. That example is built only when AquariTK is configured with
`AQR_WITH_VULKAN=ON`; `native_view` itself doesn't depend on Vulkan.

To show web content, use the `aqr::web_servo` web view instead. See the
[build options](../reference/build-options.md) for `AQR_WITH_SERVO`.

## Create the view

```cpp
--8<-- "docs/snippets/how-to/native_view.cpp:view"
```

The view's callbacks follow the surface's life:

| Callback | Runs when | Do this |
| --- | --- | --- |
| [`on_attach(handles, size)`](../api/widgets/native_view.md#native_view.on_attach) | the surface is created, the first time the view is shown | create your swapchain or context |
| [`on_resize(size)`](../api/widgets/native_view.md#native_view.on_resize) | the view's size or the display scale changes | resize your buffers |
| [`on_visible(visible)`](../api/widgets/native_view.md#native_view.on_visible) | the surface is hidden or shown again | pause and resume rendering |
| [`on_detach()`](../api/widgets/native_view.md#native_view.on_detach) | the view leaves its window | release everything that uses the handles |
| [`on_error(message)`](../api/widgets/native_view.md#native_view.on_error) | the surface can't be created | show the message |

[`native_view_size`](../api/widgets/native_view.md#native_view_size) gives the buffer size in device pixels, and the scale in device pixels per
logical unit.

The callbacks run on the UI thread. If you render on another thread, as the Vulkan example
does, synchronize with it in the callbacks. Stop the thread in [`on_detach`](../api/widgets/native_view.md#native_view.on_detach), before it returns, because
the handles are no longer valid afterwards.

## Use the native handles

[`native_handles`](../api/platform/window.md#native_handles) is a `std::variant` with one alternative per window system: [`wayland_handles`](../api/platform/window.md#wayland_handles),
[`x11_handles`](../api/platform/window.md#x11_handles) and [`win32_handles`](../api/platform/window.md#win32_handles). Check which one you got and create your surface from it:

```cpp
--8<-- "docs/snippets/how-to/native_view.cpp:handles"
```

| Window system | Handles | Vulkan surface extension |
| --- | --- | --- |
| Wayland | `display` (`wl_display*`), `surface` (`wl_surface*`) | `VK_KHR_wayland_surface` |
| X11 | `connection` (`xcb_connection_t*`), `window` (`xcb_window_t`) | `VK_KHR_xcb_surface` |
| Windows | `instance` (`HINSTANCE`), `window` (`HWND`), as `void*` | `VK_KHR_win32_surface` |

The `create_surface` function in `examples/native_view.cpp` turns each of them into a Vulkan
surface.

## Size and placement

[`.preferred_size(size)`](../api/widgets/widget.md#widget.preferred_size) sets the size the view asks for in layout, and the layout can make it
larger or smaller, like any element. To let it take the space left over in the window, wrap it
in [`layout_item(view).stretch(1)`](../api/widgets/layout_item.md#layout_item.stretch).

The native surface is drawn on top of the window's content in its area, so AquariTK widgets can't
overlap it. The surface is hidden, and [`on_visible(false)`](../api/widgets/native_view.md#native_view.on_visible) called, while the view is scrolled
partly out of sight, transformed, or made fully transparent.

## Input

The view receives input like other widgets, and passes it to your callbacks:

- [`on_mouse(event)`](../api/widgets/native_view.md#native_view.on_mouse) for pointer events; return true to use the event.
- [`on_key(event)`](../api/widgets/native_view.md#native_view.on_key) and [`on_focus(focused)`](../api/widgets/native_view.md#native_view.on_focus) for the keyboard.
- [`on_text_input(event)`](../api/widgets/native_view.md#native_view.on_text_input) and [`.input_method(state)`](../api/widgets/native_view.md#native_view.input_method) for text typed through an input method.
- [`.cursor(shape)`](../api/widgets/native_view.md#native_view.cursor) for the pointer shape over the view.

## Full program

??? example "docs/snippets/how-to/native_view.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/native_view.cpp"
    ```
