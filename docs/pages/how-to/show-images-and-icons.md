# Show images and icons

[`aqr::picture`](../api/widgets/picture.md#picture) shows an image at any size. [`aqr::icon`](../api/widgets/icon.md#icon) shows a small image in one color that follows
the theme, and buttons can carry an icon. The code comes from
[`docs/snippets/how-to/images.cpp`](#full-program), which needs no image files.

## Get an image

Pictures and icons show two kinds of content:

- [`aqr::image`](../api/image/pixels.md#image) holds pixels. Load one with [`load_image(path)`](../api/image/decode.md#load_image), decode bytes you already have with
  [`decode_image(bytes)`](../api/image/decode.md#decode_image), or make one from RGBA values:

  ```cpp
  --8<-- "docs/snippets/how-to/images.cpp:pixels"
  ```

- [`aqr::svg_document`](../api/image/svg.md#svg_document) holds vector shapes that stay sharp at every size. Load one with
  [`load_svg(path)`](../api/image/svg.md#load_svg), or parse markup:

  ```cpp
  --8<-- "docs/snippets/how-to/images.cpp:svg"
  ```

  The SVG support covers shapes, paths, fills, strokes and gradients. Text, filters, masks and
  `<use>` aren't drawn.

The loading and parsing functions return a `std::expected`, holding the content or an error
message.

For a high-density asset, such as a 2x PNG, call [`.with_scale(2)`](../api/image/pixels.md#image.with_scale) on the image, so it shows at
half its pixel size.

## Show a picture

Give the picture a size, and choose how the image fills it:

```cpp
--8<-- "docs/snippets/how-to/images.cpp:picture"
```

| [`image_fit`](../api/widgets/picture.md#image_fit) | The image |
| --- | --- |
| `contain` | fits inside, keeping its shape |
| `cover` | fills the area, keeping its shape and cropping the rest |
| `fill` | stretches to the area |
| `none` | keeps its natural size |
| `scale_down` | acts like `none`, or like `contain` when it's too large |

[`picture_style`](../api/widgets/picture.md#picture_style) sets the `corner_radius`, the `sampling` and a `placeholder` color.

A picture also plays animated GIF and WebP files. Load them with [`load_animation(path)`](../api/image/decode.md#load_animation), and pause
them with [`.playing(false)`](../api/widgets/picture.md#picture.playing). While the system asks for reduced motion, the picture shows the first
frame.

## Load images in the background

Decoding a large photo takes time. [`load_image_async`](../api/image/loading.md#load_image_async) reads and decodes the file on a background
thread, and the picture shows its placeholder until it's done:

```cpp
--8<-- "docs/snippets/how-to/images.cpp:load"
```

`source_size` decodes a smaller copy that still covers the given size, which saves memory for
thumbnails. If the file is missing or can't be decoded, the placeholder stays.
[`load_svg_async`](../api/image/loading.md#load_svg_async) and [`load_animation_async`](../api/image/loading.md#load_animation_async) work the same way.

## Show icons

An icon draws its content in the theme's text color at the theme's icon size, so it matches the
text beside it and changes with the theme:

```cpp
--8<-- "docs/snippets/how-to/images.cpp:icons"
```

- [`button(text).icon(content)`](../api/controls/button.md#button.icon) puts an icon before the text.
- [`icon_button(content, label)`](../api/controls/button.md#icon_button) shows only the icon. The label becomes its tooltip and the name
  screen readers say, so always give one.

[`icon_style`](../api/widgets/icon.md#icon_style) sets the `size` and `fill`. For a full-color image, such as an app logo, set
`.tinted = false`.

## Full program

??? example "docs/snippets/how-to/images.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/images.cpp"
    ```
