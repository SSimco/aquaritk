# Open windows and dialogs

This guide opens a second window, asks for confirmation before a window closes, and shows the
system's file dialogs. The confirmation and save dialog come from
[`docs/snippets/how-to/dialogs.cpp`](#full-programs), a small notes editor that asks before
discarding unsaved text.

## Open another window

[`window_when(open, factory)`](../api/widgets/window.md#window_when) shows a window while a [`signal<bool>`](../api/core/signal.md#signal) is true. The factory runs each
time the window opens, and closing the window sets the signal to false. From
`examples/windows.cpp`:

```cpp
--8<-- "examples/windows.cpp:settings"
```

`window_when` is an element. Put it anywhere in the content of an open window:

```cpp
--8<-- "examples/windows.cpp:open"
```

The two windows share the `settings` signals, so a change in one shows in the other at once.

## Show a modal dialog

[`dialog(open, factory)`](../api/widgets/window.md#dialog) works like `window_when`, but the dialog blocks input to the window that
holds it until it closes. Escape closes it. This is the confirmation dialog of the notes editor:

```cpp
--8<-- "docs/snippets/how-to/dialogs.cpp:confirm"
```

## Confirm before a window closes

Without a handler, a window closes when the user closes it. With [`.on_close_request(handler)`](../api/widgets/window.md#window.on_close_request),
it closes only if the handler calls [`accept()`](../api/widgets/window.md#close_request.accept) on the [`close_request`](../api/widgets/window.md#close_request) it receives:

```cpp
--8<-- "docs/snippets/how-to/dialogs.cpp:window"
```

The handler can keep a copy of the request and accept it later, as the dialog's Discard button
does. While a copy exists, the window ignores more close requests. Drop the copy, as `finish` and
[`on_closed`](../api/widgets/window.md#window.on_closed) do, to let the next request through.

## Open and save files

[`open_file`](../api/gui/file_dialog.md#open_file), [`open_folder`](../api/gui/file_dialog.md#open_folder) and [`save_file`](../api/gui/file_dialog.md#save_file) show the system's file dialog. Each takes an options
struct and a callback, and returns a [`file_dialog`](../api/gui/file_dialog.md#file_dialog) handle. The dialog stays open only while you
keep the handle, so store it somewhere that outlives the call:

```cpp
--8<-- "docs/snippets/how-to/dialogs.cpp:save"
```

The callback receives a [`file_dialog_result`](../api/platform/file_dialog.md#file_dialog_result):

- An error when no file chooser is available or the request failed.
- An empty list when the user cancelled.
- Otherwise the chosen paths. Only `open_file` and `open_folder` with `.multiple = true` return
  more than one.

The options set the title, `filters`, the starting `folder`, and for `save_file` the suggested
`name`. By default the dialog is modal to the window that opened it; set `.modal = false` to keep
that window usable.

## Full programs

??? example "examples/windows.cpp"

    ```cpp
    --8<-- "examples/windows.cpp"
    ```

??? example "docs/snippets/how-to/dialogs.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/dialogs.cpp"
    ```
