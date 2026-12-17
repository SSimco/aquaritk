# Handle touch and gestures

A tap on a touch screen works as a click, so buttons and the other controls work with touch as
they are. For your own content, such as a map or a picture, add handlers for hovering,
double-clicks, pans and pinches. The code comes from
[`docs/snippets/how-to/gestures.cpp`](#full-program).

## Draw content that can move

The drawing below reads a zoom factor and an offset from signals, so changing them redraws it:

```cpp
--8<-- "docs/snippets/how-to/gestures.cpp:state"
```

[Draw custom graphics](draw-custom-graphics.md) explains `draw` and the canvas.

## Add the handlers

Any widget takes these handlers:

```cpp
--8<-- "docs/snippets/how-to/gestures.cpp:gestures"
```

- [`.on_pan(handler)`](../api/widgets/widget.md#widget.on_pan) receives a [`pan_event`](../api/platform/input.md#pan_event) when a finger drags on a touch screen, or several fingers
  swipe on a touchpad. `delta` is the movement since the last event, and `translation` the total
  since the pan began.
- [`.on_pinch(handler)`](../api/widgets/widget.md#widget.on_pinch) receives a [`pinch_event`](../api/platform/input.md#pinch_event) when two fingers move apart or together. `scale` is the
  distance between them divided by the distance at the start, so multiply it with the zoom you
  had then, as `pinch` does. `rotation` is the turn since the last event, in degrees.
- [`.on_double_click(handler)`](../api/widgets/widget.md#widget.on_double_click) runs on a second click within the desktop's double-click interval.
- [`.on_hover(handler)`](../api/widgets/widget.md#widget.on_hover) runs with true when the pointer enters the widget or its content, and with
  false when it leaves, or when the widget is disabled or removed.

Each gesture has a [`gesture_phase`](../api/platform/input.md#gesture_phase): `begin`, then `update` as it moves, then `end`, or `cancel` if
the system takes it away. What the handler returns for `begin` decides who gets the gesture: true
keeps all its later events, and false lets a widget further out have it.

A mouse drag isn't a pan. To move the content with a mouse too, handle the press, move and release
in [`.on_mouse(handler)`](../api/widgets/widget.md#widget.on_mouse), or the scroll wheel, as the gallery's Input and data page does.

## Choose a direction

A finger drag becomes a pan once it moves past the desktop's drag threshold. The pan goes to the
innermost widget under the finger whose handler accepts the direction it moved in. The second
argument to `on_pan` sets that direction: with [`pan_axis::horizontal`](../api/widgets/widget.md#pan_axis), a mostly vertical drag passes
to a widget further out, so a strip of cards can swipe sideways inside an area that pans up and
down. The default, `pan_axis::any`, accepts both.

## Track each finger

For full control, such as a drawing pad, [`.on_touch(handler)`](../api/widgets/widget.md#widget.on_touch) receives every contact as a
[`touch_event`](../api/platform/input.md#touch_event):

```cpp
--8<-- "docs/snippets/how-to/gestures.cpp:touch"
```

The type is `down`, `move`, `up` or `cancel`, and `id` tells the fingers apart until each lifts.
Returning true on `down` takes the contact, so its later events come to this handler, and it
doesn't become a pan or a click. `position` is in window coordinates.

## Full program

??? example "docs/snippets/how-to/gestures.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/gestures.cpp"
    ```
