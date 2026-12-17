# Animate changes

An animated value is a signal that moves toward a target over several frames. Anything that reads
it, such as a style or a position, updates on each frame. The code comes from
[`docs/snippets/how-to/animation.cpp`](#full-program).

## Move a value to a target

Create an [`aqr::animated<T>`](../api/core/animation.md#animated) with a starting value, and call [`animate_to`](../api/core/animation.md#animated.animate_to) to move it:

```cpp
--8<-- "docs/snippets/how-to/animation.cpp:animated"
```

Read the value inside a lambda, as [`translate`](../api/widgets/layer.md#layer.translate) does, so the reader follows it. A [`layer`](../api/widgets/layer.md#layer) moves,
fades or scales its content without a new layout, so it suits values that change every frame.

`animate_to` accepts a callback as a third argument, which runs when the value arrives. Calling
`animate_to` again mid-way starts from where the value is, so a fast second click turns the
motion around smoothly. [`set(value)`](../api/core/animation.md#animated.set) jumps to the value without moving.

`float`, [`point`](../api/core/geometry.md#point), [`size`](../api/core/geometry.md#size) and [`color`](../api/core/color.md#color) can be animated. To animate your own type, specialize
[`aqr::animation_traits`](../api/core/animation.md#animation_traits) with functions that turn it into an array of floats and back.

## Choose the motion

| Motion | Moves | Set |
| --- | --- | --- |
| [`aqr::tween`](../api/core/animation.md#tween) | over a fixed time, along an easing curve | `duration`, `curve` |
| [`aqr::spring`](../api/core/animation.md#spring) | like a weight on a spring | `response`, `damping_ratio` |

A tween suits fades and color changes. The curves are [`linear`](../api/core/animation.md#linear), [`ease_in`](../api/core/animation.md#ease_in), [`ease_out`](../api/core/animation.md#ease_out) and
[`ease_in_out`](../api/core/animation.md#ease_in_out), the default, or a `cubic_bezier{x1, y1, x2, y2}`.

A spring suits movement. With a `damping_ratio` below 1 it overshoots and settles, and the lower
the ratio, the more it bounces. A spring that changes target keeps its speed, so interrupted
motion stays natural.

## Follow a signal

When the target already comes from a signal, [`aqr::animate`](../api/core/animation.md#animate) makes an animated value that follows
it:

```cpp
--8<-- "docs/snippets/how-to/animation.cpp:follow"
```

Each time `target_color` returns a new value, `tint` moves to it. There's no need to call
`animate_to` in the click handler.

## Animate content in and out

[`aqr::when`](../api/widgets/when.md#when) shows content while a condition holds. If its factory takes an `animated<float>`, the
value runs from 0 to 1 as the content appears and back to 0 before it's removed:

```cpp
--8<-- "docs/snippets/how-to/animation.cpp:when"
```

[`.transition(motion)`](../api/widgets/when.md#when.transition) sets how the value moves. Here the content fades in and grows to its full
height.

[Navigation](navigate-between-pages.md) has transitions of its own.

## Animate style changes

Controls can move smoothly from one style to the next, such as when the theme changes or a
button's style depends on a signal. Provide a [`style_transition`](../api/widgets/widget.md#style_transition) to the part of the tree that
should animate:

```cpp
--8<-- "docs/snippets/how-to/animation.cpp:style"
```

Here the toggle button's hover and press effects fade in and out. Colors and other fields that only change
how a widget is drawn animate, and fields that change its size switch at once.

A widget's own [`.transition(motion)`](../api/widgets/widget.md#styled_widget.transition) takes the place of the provided one,
and `.transition(std::nullopt)` makes that widget change at once.

## Reduced motion

When the desktop asks for reduced motion, animated values jump to their targets and `animate_to`
callbacks still run. Animated pictures show their first frame, and indeterminate progress bars
stop moving. Your code needs no checks of its own.

To leave out an effect entirely under reduced motion, read
[`aqr::system_preferences().reduced_motion()`](../api/gui/preferences.md#system_preferences), as described in
[Follow desktop settings](follow-desktop-settings.md).

## Full program

??? example "docs/snippets/how-to/animation.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/animation.cpp"
    ```
