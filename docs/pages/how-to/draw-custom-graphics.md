# Draw custom graphics

[`aqr::draw`](../api/widgets/draw.md#draw) is an element that you paint yourself. Use it for charts, previews, and decorations that
no control provides. The code comes from [`docs/snippets/how-to/graphics.cpp`](#full-program).

## Paint shapes

[`draw(size, painter)`](../api/widgets/draw.md#draw) takes the element's size and a function that receives the [`canvas`](../api/gfx/canvas.md#canvas), the
element's bounds, and the current theme:

```cpp
--8<-- "docs/snippets/how-to/graphics.cpp:shapes"
```

The bounds are in window coordinates, so offset your drawing by `bounds.x` and `bounds.y`.
Take colors from the theme, as the example does with `theme.colors.accent`, and the drawing
follows light and dark themes.

The canvas calls, by what they draw:

| Draw | Call |
| --- | --- |
| rectangles and circles | [`fill_rounded_rect`](../api/gfx/canvas.md#canvas.fill_rounded_rect), [`stroke_rounded_rect`](../api/gfx/canvas.md#canvas.stroke_rounded_rect), [`fill_circle`](../api/gfx/canvas.md#canvas.fill_circle) |
| lines and arcs | [`draw_line`](../api/gfx/canvas.md#canvas.draw_line), [`stroke_arc`](../api/gfx/canvas.md#canvas.stroke_arc) |
| any shape | [`fill_path`](../api/gfx/canvas.md#canvas.fill_path), [`stroke_path`](../api/gfx/canvas.md#canvas.stroke_path) with a [`path`](../api/core/path.md#path) built from [`move_to`](../api/core/path.md#path.move_to), [`line_to`](../api/core/path.md#path.line_to), [`cubic_to`](../api/core/path.md#path.cubic_to), [`arc`](../api/core/path.md#path.arc) and `close` |
| pictures | [`draw_image`](../api/gfx/canvas.md#canvas.draw_image), [`draw_svg`](../api/gfx/canvas.md#canvas.draw_svg) |

`fill_path` and `stroke_path` take a brush: a [`color`](../api/core/color.md#color), or a [`gradient::linear`](../api/core/path.md#gradient.linear) or
[`gradient::radial`](../api/core/path.md#gradient.radial).

For text, put a [`label`](../api/widgets/label.md#label) over the drawing in a [`stack`](../api/widgets/stack.md#stack), as the button in the next section does.

## Redraw when data changes

The painter runs inside an effect, so it runs again whenever a signal it reads changes. This
painter reads the stroke width and the rotation from signals that two sliders set:

```cpp
--8<-- "docs/snippets/how-to/graphics.cpp:reactive"
```

[`push_transform`](../api/gfx/canvas.md#canvas.push_transform) moves, rotates or scales everything drawn until the matching [`pop_transform`](../api/gfx/canvas.md#canvas.pop_transform).
[`push_clip`](../api/gfx/canvas.md#canvas.push_clip) and [`pop_clip`](../api/gfx/canvas.md#canvas.pop_clip), and [`push_opacity`](../api/gfx/canvas.md#canvas.push_opacity) and [`pop_opacity`](../api/gfx/canvas.md#canvas.pop_opacity), work the same way.

An [`animated<T>`](../api/core/animation.md#animated) value works like a signal too, so a painter that reads one redraws on each frame
of the animation. This button fills from the left when clicked:

```cpp
--8<-- "docs/snippets/how-to/graphics.cpp:animated"
```

## Handle the pointer

[`.on_mouse(handler)`](../api/widgets/draw.md#draw.on_mouse) receives each pointer event with the element's bounds. Return true to take
the event. Clicking this pad moves the dot to the pointer:

```cpp
--8<-- "docs/snippets/how-to/graphics.cpp:mouse"
```

For a drawn element that takes keyboard focus, has a style, or describes itself to screen
readers, write a [custom widget](write-a-custom-widget.md) instead.

## Full program

??? example "docs/snippets/how-to/graphics.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/graphics.cpp"
    ```
