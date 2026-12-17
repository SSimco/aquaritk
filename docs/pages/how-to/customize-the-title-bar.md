# Customize the title bar

By default the desktop draws a window's title bar. To put your own controls there, such as a menu or
a search field, draw the title bar in the window instead. The code comes from
[`docs/snippets/how-to/title_bar.cpp`](#full-program).

## Build the title bar

[`aqr::title_bar`](../api/widgets/title_bar.md#title_bar) shows a title and the window buttons. [`.start`](../api/widgets/title_bar.md#title_bar.start) and [`.end`](../api/widgets/title_bar.md#title_bar.end) add your own content
before and after the title:

```cpp
--8<-- "docs/snippets/how-to/title_bar.cpp:bar"
```

The title bar behaves like the desktop's:

- dragging it moves the window, and double-clicking it maximizes or restores the window;
- right-clicking it opens the desktop's window menu;
- its buttons minimize, maximize and close the window.

A button the desktop doesn't offer is hidden. Some Wayland desktops don't offer minimize, for
example. [`title_bar_style`](../api/widgets/title_bar.md#title_bar_style) sets the colors, the title text and the button marks.

## Put it in the window

Turn off the desktop's decorations and install the title bar:

```cpp
--8<-- "docs/snippets/how-to/title_bar.cpp:window"
```

Without its decorations, the window still resizes from its edges.

Some desktops, such as GNOME, never draw title bars. On them, a window that keeps
[`.decorations(true)`](../api/widgets/window.md#window.decorations) gets a plain `aqr::title_bar` from AquariTK, so it can always be moved and
closed.

## Follow the window's state

Two signals connect the title bar to the window:

```cpp
--8<-- "docs/snippets/how-to/title_bar.cpp:state"
```

- [`.fullscreen(signal)`](../api/widgets/window.md#window.fullscreen) enters and leaves fullscreen when you set the signal, and is updated when
  the desktop changes it. [`.maximized(signal)`](../api/widgets/window.md#window.maximized) works the same way.
- [`.actions(signal)`](../api/widgets/window.md#window.actions) receives the [`window_actions`](../api/platform/window.md#window_actions) the desktop offers: `minimize`, `maximize`,
  `fullscreen` and `window_menu`. The Fullscreen button above shows only when the desktop
  supports it.

## Full program

??? example "docs/snippets/how-to/title_bar.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/title_bar.cpp"
    ```
