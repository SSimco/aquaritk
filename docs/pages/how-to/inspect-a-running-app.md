# Inspect a running app

The inspector is a window that shows the elements of your app while it runs, and the properties of
the one you select. Logging prints what AquariTK and your own code are doing. The code comes from
[`docs/snippets/how-to/inspector.cpp`](#full-program).

## Turn on the inspector

The inspector is a separate module, so apps that don't use it don't carry it. Link your target to
`aqr::inspect`, import `aqr.inspect`, and call `enable_inspector` before [`aqr::run`](../api/widgets/app.md#run):

```cpp
--8<-- "docs/snippets/how-to/inspector.cpp:enable"
```

Then press Ctrl+Shift+I in any window of the app to open or close it. To open it when the app
starts, set `AQR_INSPECT=1`:

```sh
AQR_INSPECT=1 ./myapp
```

You might call `enable_inspector` only in debug builds, or behind a command-line option.

## Find an element

The left side of the inspector lists the element tree of each window. Select an element there, or
press **Pick** and click it in your window. Ctrl+Shift+click picks an element at any time, and
Escape stops picking. The selected element is outlined in its window.

The right side shows the element's properties:

- its kind, such as `button` or `label`, and its position and size;
- the settings that kind reports, such as a label's text;
- the effects it runs, how often each has run, and the signals each reads. An effect that runs far
  more often than you expect points to a signal that changes too often.

The margin, padding, hidden and disabled fields can be edited, to try a change without rebuilding.
**Reset edits** puts them back. Your own widgets can report settings too, by overriding
[`inspect`](../api/widgets/widget_node.md#widget_node.inspect), as in [Write a custom widget](write-a-custom-widget.md).

## Read the log

AquariTK writes warnings and errors to stderr. To see more, set `AQR_LOG` to a list of rules,
each a category and a level:

```sh
AQR_LOG=aqr.platform=debug ./myapp
AQR_LOG=debug,aqr.gfx=off ./myapp
```

- The levels are `trace`, `debug`, `info`, `warning`, `error` and `off`.
- A category covers the categories under it, so `aqr.platform` includes `aqr.platform.notifications`.
  `aqr.platform.*` covers only those under it.
- A level without a category applies to all of them.
- Later rules take precedence over earlier ones.

## Log from your own code

Name a category for each part of your app, with dots for parts within parts:

```cpp
--8<-- "docs/snippets/how-to/inspector.cpp:category"
```

Then log with [`log_trace`](../api/core/log.md#log_trace), [`log_debug`](../api/core/log.md#log_debug), [`log_info`](../api/core/log.md#log_info), [`log_warning`](../api/core/log.md#log_warning) or [`log_error`](../api/core/log.md#log_error). They take a
`std::format` string, checked when you compile:

```cpp
--8<-- "docs/snippets/how-to/inspector.cpp:log"
```

A message below its category's level costs only a check, and its arguments aren't formatted.

Set your app's default levels with [`set_log_filter`](../api/core/log.md#set_log_filter), in the same rule format. Rules in `AQR_LOG`
take precedence, so users can still turn logging up or down:

```cpp
--8<-- "docs/snippets/how-to/inspector.cpp:filter"
```

To send messages somewhere other than stderr, such as a log file, pass a function to
[`set_log_sink`](../api/core/log.md#set_log_sink). It receives each message with its level, category, time and source location.

## Full program

??? example "docs/snippets/how-to/inspector.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/inspector.cpp"
    ```
