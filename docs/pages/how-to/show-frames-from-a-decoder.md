# Show frames from a decoder

A video decoder, a camera or a remote desktop client produces a new picture many times a second.
Converting each one to an [`aqr::image`](../api/image/pixels.md#image) would upload a new texture every time. An
[`aqr::external_image`](../api/gfx/external_image.md#external_image) keeps one texture and replaces its pixels instead. The code comes from
[`docs/snippets/how-to/frames.cpp`](#full-program).

## Produce the pixels

Frames are four bytes per pixel, row by row. The snippet's stand-in decoder fills a buffer with a
moving gradient:

```cpp
--8<-- "docs/snippets/how-to/frames.cpp:decode"
```

The buffer is held by a `std::shared_ptr`, because the image reads it after `decode_frame`
returns, as the next section shows.

## Replace the frame

[`update(shm_frame)`](../api/gfx/external_image.md#external_image.update) gives the image a new frame:

```cpp
--8<-- "docs/snippets/how-to/frames.cpp:update"
```

The [`shm_frame`](../api/gfx/external_image.md#shm_frame) only borrows the pixels:

- `pixels` must stay valid and unchanged until `release` runs. `release` runs on the UI thread
  once the image no longer needs the frame, so it's the place to free the buffer or hand it back
  to the decoder. Here the lambda holds a copy of the `shared_ptr`, and the buffer is freed with
  it.
- [`pixel_format`](../api/gfx/external_image.md#pixel_format) gives the byte order: `bgrx8` and `rgbx8` ignore the fourth byte, and the
  `_premultiplied` formats use it as alpha, with the color already multiplied by it.
- `stride` is the number of bytes from one row to the next, for decoders that pad their rows. 0
  means `width * 4`.
- `damage` lists the rectangles that changed since the last frame, so the renderer can upload
  only those. Leave it empty when the whole frame changed.

Call `update` on the UI thread. A decoder running on its own thread can post each finished frame
to the UI thread, as described in [Run background work](run-background-work.md).

## Draw it

[`canvas.draw_external(rect, image)`](../api/gfx/canvas.md#canvas.draw_external) draws the current frame, scaled to the rectangle:

```cpp
--8<-- "docs/snippets/how-to/frames.cpp:draw"
```

A `draw` painter redraws when a signal it reads changes, but an `external_image` isn't a signal.
So `show_next` also counts frames in `frame_number`, and the painter reads it, which makes each
update repaint the drawing. [`.with_timer(...)`](../api/widgets/widget.md#element.with_timer) calls `show_next` 25 times a second while the drawing is
shown.

## Use GPU frames on Linux

A decoder that renders on the GPU can pass a [`dmabuf_frame`](../api/gfx/external_image.md#dmabuf_frame) to `update` instead, which shows the
frame without copying it through memory. Its format and modifier must be ones the graphics device
supports: a custom widget's node gets the list from [`dmabuf_formats()`](../api/widgets/widget_node.md#widget_node.dmabuf_formats), which is empty when the
window can't take DMA-BUF frames. Keep the descriptors open, and the buffer unwritten, until
`release` runs.

## Full program

??? example "docs/snippets/how-to/frames.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/frames.cpp"
    ```
