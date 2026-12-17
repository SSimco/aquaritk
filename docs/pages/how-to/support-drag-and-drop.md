# Support drag and drop

Any widget can take drops from other apps and from your own, and start drags that other apps can
take. The code comes from [`docs/snippets/how-to/drag_drop.cpp`](#full-program).

## Take dropped files

[`.on_file_drop`](../api/widgets/widget.md#widget.on_file_drop) receives files dragged from a file manager:

```cpp
--8<-- "docs/snippets/how-to/drag_drop.cpp:files"
```

The handler runs in phases, given by `event.phase`:

| Phase | When | Return |
| --- | --- | --- |
| `enter`, `move` | the drag is over the widget | `true` to accept here, `false` to let a parent widget take it |
| `leave` | the drag left, or ended elsewhere | ignored |
| `drop` | the user released over the widget | whether the widget took the files |

`event.paths` holds the files, and is valid only during the call. While hovering it can be empty,
because files passed through the desktop portal arrive only on drop. Copy the paths you need.

## Take other data

[`.on_drop`](../api/widgets/widget.md#widget.on_drop) receives drags of any format, such as text or images. A drag offers its data in
several formats, listed by MIME type in [`event.mime_types`](../api/platform/input.md#drop_event.mime_types):

```cpp
--8<-- "docs/snippets/how-to/drag_drop.cpp:drop"
```

- While the drag hovers, return a [`drop_answer`](../api/platform/input.md#drop_answer) with the actions the widget allows, or
  `std::nullopt` to refuse it.
- At the drop, call [`event.request(type, callback)`](../api/platform/input.md#drop_event.request) for the format you want. The callback
  receives the bytes later, or an empty optional if the source couldn't supply them.

[`text_mime_type`](../api/platform/window.md#text_mime_type) is UTF-8 text. Some apps offer only `"text/plain"`, so check for that too if
you take text from older programs.

The `actions` are `copy`, `move` and `link`, combined with `|`. At the drop, [`event.action`](../api/platform/input.md#drop_event.action)
says which one to perform. Wayland has no link action.

## Start a drag

[`.on_drag_start`](../api/widgets/widget.md#widget.on_drag_start) makes a widget a drag source. When a press moves past the desktop's drag
threshold, the handler returns what to drag, or `std::nullopt` to leave the press alone:

```cpp
--8<-- "docs/snippets/how-to/drag_drop.cpp:drag"
```

- [`formats`](../api/widgets/widget.md#drag_request.formats) are the same [`clipboard_format`](../api/platform/window.md#clipboard_format) values the [clipboard](use-the-clipboard.md) uses,
  such as [`text_clipboard_format(text)`](../api/gui/clipboard.md#text_clipboard_format) and [`png_clipboard_format(image)`](../api/gui/clipboard.md#png_clipboard_format). Offer several so more
  apps can take the drag. Each one's data is produced only when a target asks for it.
- `icon` is an image shown under the pointer, with [`hotspot`](../api/widgets/widget.md#drag_request.hotspot) as the pointer's place in it.
- [`on_finished`](../api/widgets/widget.md#drag_request.on_finished) runs once when the drag ends. Its `action` is what the target did, or `none`.
  [`dropped`](../api/platform/input.md#drag_result.dropped) is `false` if the user cancelled with Escape.

When the action is `move`, the source removes its own copy in `on_finished`.

## Full program

??? example "docs/snippets/how-to/drag_drop.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/drag_drop.cpp"
    ```
