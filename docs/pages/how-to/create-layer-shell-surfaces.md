# Create layer shell surfaces

A *layer surface* sits outside the normal stack of windows, on one of the desktop's layers. Use it
for panels, docks, on-screen displays, notifications of your own, and lock screens. The code comes
from [`docs/snippets/how-to/layer_shell.cpp`](#full-programs).

Layer surfaces work on Wayland, X11 and Windows, with these differences:

- On Wayland, they need a compositor that supports the wlr-layer-shell protocol. Without it, the
  surface doesn't open and reports an error instead.
- On X11 and Windows, `overlay` is the same as `top`, and `exclusive` keyboard focus can't keep
  the user from switching away, so a lock screen needs Wayland. On X11, reserving space at the
  screen edge depends on the window manager.

## Show a panel

[`layer_surface_when(open, factory)`](../api/widgets/window.md#layer_surface_when) shows a surface while a [`signal<bool>`](../api/core/signal.md#signal) is true, like
[`window_when`](../api/widgets/window.md#window_when) does for windows. This panel stretches along the top or bottom of the screen:

```cpp
--8<-- "docs/snippets/how-to/layer_shell.cpp:panel"
```

- [`.anchors`](../api/widgets/window.md#layer_surface.anchors) names the screen edges the surface sticks to. A surface anchored to both edges of an
  axis stretches across it, and one anchored to neither is centered on it.
- [`.auto_exclusive_zone()`](../api/widgets/window.md#layer_surface.auto_exclusive_zone) reserves the panel's height at that edge, so maximized windows don't
  cover it. [`.exclusive_zone(length)`](../api/widgets/window.md#layer_surface.exclusive_zone) reserves a fixed amount instead.
- [`.keyboard`](../api/widgets/window.md#layer_surface.keyboard) says whether the surface can take keyboard focus: `none`, the default; `on_demand`,
  when clicked, like a window; or `exclusive`, taking focus from everything else, as a lock screen
  does.
- [`.layer_namespace`](../api/widgets/window.md#layer_surface.layer_namespace) names the surface's purpose. Compositors and window managers can match it in
  their rules. On X11 and Windows, it's also the window title.
- [`.on_error`](../api/widgets/window.md#layer_surface.on_error) receives the reason when the surface can't open. The open signal becomes false
  first.

Like a window's, the surface's properties can follow signals. Here the panel moves between the top
and the bottom edge as `at_bottom` changes.

## Place a surface on top of windows

[`.layer(...)`](../api/widgets/window.md#layer_surface.layer) picks the layer: `background`, `bottom`, `top` (the default), or `overlay`, which
is above full-screen windows. This on-screen display goes on the overlay layer, at a position
given by margins from the top-left corner. Since it only shows information,
[`.click_through(true)`](../api/widgets/window.md#layer_surface.click_through) lets pointer input pass through it to the windows below:

```cpp
--8<-- "docs/snippets/how-to/layer_shell.cpp:overlay"
```

Margins only apply on anchored edges, so the surface is anchored to the top and left. A slider in
the main window changes `offset`, which moves the surface.

## Run a surface as the application

For a program that is only a panel or a dock, pass the surface to [`run`](../api/widgets/app.md#run) instead of a window:

```cpp
--8<-- "docs/snippets/how-to/panel.cpp:run"
```

The application runs until the surface closes or the application calls [`aqr::quit`](../api/gui/application.md#quit). `run` returns 1 if the
surface can't open.

## Full programs

??? example "docs/snippets/how-to/layer_shell.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/layer_shell.cpp"
    ```

??? example "docs/snippets/how-to/panel.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/panel.cpp"
    ```
