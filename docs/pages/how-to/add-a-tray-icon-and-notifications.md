# Add a tray icon and notifications

This guide puts an icon with a menu in the system tray, and sends desktop notifications that the
user can act on. The tray code comes from [`docs/snippets/how-to/tray.cpp`](#full-programs), and the
notifications from [`docs/snippets/how-to/notifications.cpp`](#full-programs).

## Create the tray icon

[`tray_icon(image)`](../api/controls/tray.md#tray_icon) takes an image or SVG document, and its modifiers set what the tray shows:

```cpp
--8<-- "docs/snippets/how-to/tray.cpp:tray"
```

- [`.title`](../api/controls/tray.md#tray_icon.title) and [`.tooltip`](../api/controls/tray.md#tray_icon.tooltip) name the application and describe its state. Both can follow signals.
- [`.status(tray_status::needs_attention)`](../api/controls/tray.md#tray_icon.status) asks the tray to draw attention to the icon, which some
  trays show with a different icon or a highlight.
- [`.on_activate`](../api/controls/tray.md#tray_icon.on_activate) runs on the tray's main action, usually a left click.
- [`.menu`](../api/controls/tray.md#tray_icon.menu) is the menu the tray shows, usually on a right click. The tray draws it in its own
  style, so menu styles don't apply.
- [`.available(signal)`](../api/controls/tray.md#tray_icon.available) writes whether a tray is showing the icon.

## Run with the tray

Pass the tray icon to [`run`](../api/controls/tray.md#run), with the content that opens the windows:

```cpp
--8<-- "docs/snippets/how-to/tray.cpp:run"
```

The application then runs until it calls [`aqr::quit`](../api/gui/application.md#quit), even with no windows open. Windows open and
close with [`window_when`](../api/widgets/window.md#window_when) and [`dialog`](../api/widgets/window.md#dialog):

```cpp
--8<-- "docs/snippets/how-to/tray.cpp:window"
```

Not every desktop has a tray. GNOME shows tray icons only with the AppIndicator extension. When
`available` reports false, the user can't reach the application through the icon, so the snippet
quits when its window closes.

## Send a notification

Build a [`notification`](../api/gui/notification.md#notification) with a title, then add a body, an icon and buttons:

```cpp
--8<-- "docs/snippets/how-to/notifications.cpp:notification"
```

[`notify(notification)`](../api/gui/notification.md#notify) shows it and returns a [`notification_handle`](../api/gui/notification.md#notification_handle), or an error when the desktop
has no notification service. Keep the handle to withdraw the notification with [`close()`](../api/gui/notification.md#notification_handle.close), or to
replace its content with [`update(notification)`](../api/gui/notification.md#notification_handle.update):

```cpp
--8<-- "docs/snippets/how-to/notifications.cpp:notify"
```

Desktops show a few buttons at most, in the order added.

## Handle clicks on a notification

Clicks and buttons don't call a function directly. Each one names an *app action*, with a string
parameter, and the application handles actions by name. Here the actions open the downloaded file,
or show it in the file manager:

```cpp
--8<-- "docs/snippets/how-to/notifications.cpp:app-actions"
```

This works even when the notification outlives the window that sent it. On Linux, set the main
window's [`app_id`](../api/widgets/window.md#window.app_id) (or the tray icon's `id`), which the desktop uses to send actions back. Register
handlers before calling `run`, so that an action that starts the application is handled.

Treat action names and parameters as untrusted input: on Linux, any program on the session bus can
send them.

The handlers hand the file to the desktop:

- [`open_path(path)`](../api/gui/file_dialog.md#open_path) opens a file in its default application.
- [`show_in_folder(path)`](../api/gui/file_dialog.md#show_in_folder) shows a file in the file manager.
- [`open_uri(uri)`](../api/gui/file_dialog.md#open_uri) opens a link in the user's browser or mail program.

Each takes an optional callback that receives whether the desktop could do it.

## Full programs

??? example "docs/snippets/how-to/tray.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/tray.cpp"
    ```

??? example "docs/snippets/how-to/notifications.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/notifications.cpp"
    ```
