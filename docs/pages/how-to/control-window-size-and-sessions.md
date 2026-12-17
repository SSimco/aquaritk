# Control window size and sessions

A window opens at the size you request, and the user resizes, maximizes and moves it from there.
This guide limits the size, follows it, places a window on a monitor, and reopens it where the
user left it. The code comes from [`docs/snippets/how-to/window_size.cpp`](#full-program).

## Set the size and its limits

The window's modifiers set the opening size, the limits, and what the window remembers:

```cpp
--8<-- "docs/snippets/how-to/window_size.cpp:window"
```

- [`.size(...)`](../api/widgets/window.md#window.size) is the size the window opens at, in logical pixels. The desktop can change it, for example
  to fit a small screen, and a restored session replaces it.
- [`.min_size(...)`](../api/widgets/window.md#window.min_size) and [`.max_size(...)`](../api/widgets/window.md#window.max_size) keep the user's resizing within limits. Both take a signal or
  a function, so they can change while the window is open.
- The content's own minimum size is a limit too. A window doesn't shrink below what its content
  needs, and grows if the content's minimum grows. Pass `false` to [`.fit_content(...)`](../api/widgets/window.md#window.fit_content) to turn
  this off, so the window can get smaller than its content, which is then clipped.
- [`.resizable(false)`](../api/widgets/window.md#window.resizable) stops the user from resizing the window at all.

## Follow the current size

[`.current_size(signal)`](../api/widgets/window.md#window.current_size) writes the window's size to a signal whenever it changes, so content can react
to it:

```cpp
--8<-- "docs/snippets/how-to/window_size.cpp:size"
```

To change the layout by width, use [`aqr::adaptive`](../api/widgets/adaptive.md#adaptive) instead, as described in
[Adapt to the window size](adapt-to-the-window-size.md). It reacts to the space its parent gives
it, which also works inside a pane.

## Go full screen on a chosen monitor

[`aqr::monitors()`](../api/gui/application.md#monitors) lists the connected monitors, and stays up to date as they're connected and
disconnected. [`.current_monitors(signal)`](../api/widgets/window.md#window.current_monitors) writes the names of the monitors that show part of the window:

```cpp
--8<-- "docs/snippets/how-to/window_size.cpp:monitors"
```

The window above binds [`.fullscreen(signal)`](../api/widgets/window.md#window.fullscreen) to the checkbox. It's two-way: setting the signal enters or leaves
full screen, and the window writes the signal when the user changes it some other way, such as
with the desktop's shortcut. [`.maximized(signal)`](../api/widgets/window.md#window.maximized) works the same way.

[`.fullscreen_monitor(name)`](../api/widgets/window.md#window.fullscreen_monitor) picks the monitor by its connector name, such as `DP-1`. Changing it moves a
window that's already full screen. With an empty or unknown name, the desktop chooses.

[`.hide_cursor(...)`](../api/widgets/window.md#window.hide_cursor) hides the pointer over the window while its source is true, which suits a
slideshow or a video player in full screen.

## Reopen windows where the user left them

Give the window an [`.app_id(...)`](../api/widgets/window.md#window.app_id) and a [`.session_name(...)`](../api/widgets/window.md#window.session_name), and it reopens with the size, position,
monitor, and maximized or full-screen state it had when it closed. Each open window needs its own
session name.

How the placement is kept depends on the platform:

| Platform | Where the placement is kept |
| --- | --- |
| Wayland | by the compositor, if it supports the session management protocol (`xdg-session-management`) |
| X11 | in a file in `$XDG_STATE_HOME/<app_id>/`, usually `~/.local/state/<app_id>/` |
| Windows | in a file in the user's local application data folder |

On Wayland, the first window with a session name also tells the compositor why the application
started. Set [`.session_reason(...)`](../api/widgets/window.md#window.session_reason) on that window: [`session_reason::launch`](../api/platform/window.md#session_reason), the default, for a
normal start, `recover` after a crash, or `restore` when the desktop starts the application again
to restore a session.

## Make the background transparent

[`.transparent(true)`](../api/widgets/window.md#window.transparent) asks for a window with an alpha channel. The window still paints its theme's
background, so give it a [`.background(...)`](../api/widgets/window.md#window.background) color with an alpha below 1, such as
`aqr::color{0, 0, 0, 0}`, and draw the visible parts yourself.

## Full program

??? example "docs/snippets/how-to/window_size.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/window_size.cpp"
    ```
