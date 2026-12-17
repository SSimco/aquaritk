# Show tooltips and popups

Any widget can show a tooltip when the pointer rests on it, and open a popup next to itself. Both
float above the window and close on their own. The code comes from
[`docs/snippets/how-to/popups.cpp`](#full-program).

## Add a tooltip

[`.tooltip(text)`](../api/widgets/widget.md#widget.tooltip) shows text after the pointer rests on the widget for the theme's `tooltip_delay`,
500 milliseconds by default. For more than a line of text, pass an element instead:

```cpp
--8<-- "docs/snippets/how-to/popups.cpp:tooltips"
```

Text tooltips get padding of their own. Element content is shown as it is, so give it padding, as
`details` has here.

The text can be a signal or a function, so the tooltip follows the state it describes. A second
argument turns the tooltip on and off, as the next section shows.

## Open a popup from a button

[`.popup(open, content, side)`](../api/widgets/widget.md#widget.popup) shows `content` next to the widget while the `open` signal is true:

```cpp
--8<-- "docs/snippets/how-to/popups.cpp:popup"
```

The popup closes when the user presses Escape or clicks outside it, and it writes false to `open`
when it does. Set `open` to false yourself to close it from inside, as the Done button does.

- [`popup_side`](../api/platform/window.md#popup_side) places the popup `below` (the default), `above`, or at the widget's `end` or `start`.
- By default the click that closes the popup is used up. Pass [`outside_click::passes`](../api/widgets/widget.md#outside_click) as the
  fourth argument to let it reach what's under the pointer too.
- The button's tooltip is off while the panel is open, so it doesn't cover the panel.

Popups draw a frame and a background behind their content, but no padding. Like tooltip
elements, give the content its own.

## Keep typing while a popup shows

A popup takes keyboard input by default, so Tab and the arrow keys move through its content. For
suggestions under a text field, the keys must stay with the field. Pass a [`popup_options`](../api/widgets/widget.md#popup_options)
with [`takes_keys`](../api/widgets/widget.md#popup_options.takes_keys) set to false:

```cpp
--8<-- "docs/snippets/how-to/popups.cpp:options"
```

`popup_options` also takes:

- [`show_focus`](../api/widgets/widget.md#popup_options.show_focus), a function that runs as the popup opens. Return true to show the focus ring at
  once, as after opening from the keyboard.
- [`placement`](../api/widgets/widget.md#popup_options.placement), a function that returns a [`popup_placement`](../api/widgets/widget.md#popup_placement): a rectangle in window coordinates to
  open beside, in place of the widget's bounds, and an offset.

For a menu on right-click, use [`.context_menu(aqr::menu(...))`](../api/widgets/widget.md#widget.context_menu) instead, as described in
[Add menus and shortcuts](add-menus-and-shortcuts.md).

## Full program

??? example "docs/snippets/how-to/popups.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/popups.cpp"
    ```
