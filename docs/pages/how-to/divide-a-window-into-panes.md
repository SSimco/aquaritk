# Divide a window into panes

A splitter puts two panes side by side, or one above the other, with a divider the user drags to
share the space. Group boxes and separators then structure the content within a pane. The code
comes from [`docs/snippets/how-to/panes.cpp`](#full-program).

## Group related content

[`aqr::group_box(title, content)`](../api/controls/group_box.md#group_box) frames its content under a title, and [`aqr::separator()`](../api/controls/separator.md#separator) draws a
line between neighbors:

```cpp
--8<-- "docs/snippets/how-to/panes.cpp:group"
```

A separator runs along the horizontal axis by default, which suits a column. In a row, pass
`aqr::axis::vertical`. The title can be a signal or a function, like a label's text.

The sidebar's [`.min_width(160)`](../api/widgets/widget.md#widget.min_width) matters for the splitter below. While there's room, a splitter
keeps each pane at least at its minimum size, so set one on content that stops working when it's
narrow.

## Split the space between two panes

[`aqr::split_row(start, end)`](../api/controls/splitter.md#split_row) places its panes side by side, and [`aqr::split_column(top, bottom)`](../api/controls/splitter.md#split_column) one
above the other:

```cpp
--8<-- "docs/snippets/how-to/panes.cpp:split"
```

One pane, the *fixed pane*, keeps its size when the splitter grows or shrinks, and the other takes
the rest. It's the start pane unless you change it with [`.fixed_pane(...)`](../api/controls/splitter.md#split_row.fixed_pane). Here the preview keeps its
height when the window gets taller, and the message list grows.

[`.position(signal)`](../api/controls/splitter.md#split_row.position) sets the fixed pane's size in logical pixels, and writes the new size back when
the user drags the divider. Store the signal's value with your other settings to restore the
layout next time, as described in [Save settings and data](save-settings-and-data.md). Without a
position, the fixed pane starts at its preferred size.

The divider can be focused with Tab. The arrow keys then move it 10 logical pixels at a time, the
splitter style's `key_step`, and Home and End move it as far as it goes.

## Let a pane collapse

[`.collapsible(pane)`](../api/controls/splitter.md#split_row.collapsible) lets the user hide a pane by dragging the divider past half of the pane's minimum
size, or by pressing Enter on the divider. [`.collapsed(signal)`](../api/controls/splitter.md#split_row.collapsed) holds which pane is hidden, if any, so
a button can hide and show it too:

```cpp
--8<-- "docs/snippets/how-to/panes.cpp:collapse"
```

The signal holds a [`split_pane`](../api/controls/splitter.md#split_pane) while that pane is hidden, and `std::nullopt` while both show. The
splitter writes it when the user collapses or expands a pane, so the button's text stays right.
Collapsing keeps the position, and the pane comes back at the size it had.

## Full program

??? example "docs/snippets/how-to/panes.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/panes.cpp"
    ```
