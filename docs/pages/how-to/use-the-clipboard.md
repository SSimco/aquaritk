# Use the clipboard

Text controls already support cut, copy and paste. This guide copies and pastes from your own code:
text, images, and data in formats of your own. The code comes from
[`docs/snippets/how-to/clipboard.cpp`](#full-program).

## Copy and paste text

[`set_clipboard_text(text)`](../api/gui/clipboard.md#set_clipboard_text) replaces the clipboard's contents. [`request_clipboard_text(callback)`](../api/gui/clipboard.md#request_clipboard_text)
reads it. The callback runs once the other application has sent the text, which can be after
`request_clipboard_text` returns. It receives an empty string when the clipboard holds no text:

```cpp
--8<-- "docs/snippets/how-to/clipboard.cpp:text"
```

## Copy and paste images

[`set_clipboard_image(image)`](../api/gui/clipboard.md#set_clipboard_image) offers an image as PNG, and [`request_clipboard_image(callback)`](../api/gui/clipboard.md#request_clipboard_image)
reads the first image type that AquariTK can decode:

```cpp
--8<-- "docs/snippets/how-to/clipboard.cpp:image"
```

The result is a [`clipboard_result<image>`](../api/gui/clipboard.md#clipboard_result). On failure, its error says whether the clipboard was
unavailable, held no image, or held one that couldn't be decoded.

## Offer several formats

[`set_clipboard(formats)`](../api/gui/clipboard.md#set_clipboard) offers the same content in several formats, and the application that
pastes picks the one it understands. Each [`clipboard_format`](../api/platform/window.md#clipboard_format) pairs a MIME type with a function
that produces the bytes, and runs only if some application asks for that format.
[`text_clipboard_format(text)`](../api/gui/clipboard.md#text_clipboard_format) and [`png_clipboard_format(image)`](../api/gui/clipboard.md#png_clipboard_format) make the common ones:

```cpp
--8<-- "docs/snippets/how-to/clipboard.cpp:formats"
```

To read a format of your own, call [`request_clipboard(mime_type, callback)`](../api/gui/clipboard.md#request_clipboard), which delivers the
raw bytes. [`clipboard_mime_types()`](../api/gui/clipboard.md#clipboard_mime_types) lists the formats the clipboard offers right now.

## Wayland

On Wayland, only the window with keyboard focus can change the clipboard. Copy in response to the
user's input, such as a click or a shortcut, rather than from a timer or background work.

## Full program

??? example "docs/snippets/how-to/clipboard.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/clipboard.cpp"
    ```
