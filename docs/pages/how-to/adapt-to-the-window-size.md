# Adapt to the window size

Rows and columns already stretch and shrink with the window. When a narrow window needs a different
arrangement, such as a list without its detail pane, use [`aqr::adaptive`](../api/widgets/adaptive.md#adaptive). It picks content by the
width its parent gives it. The code comes from [`docs/snippets/how-to/adaptive.cpp`](#full-program).

## Give each width its own content

Pass a factory for the narrowest content, then add a breakpoint and a factory for each wider
range:

```cpp
--8<-- "docs/snippets/how-to/adaptive.cpp:factories"
```

Below 560 logical pixels `mail` shows only the folders, and from 560 up the folders and the
message side by side. Add more [`.at_least`](../api/widgets/adaptive.md#adaptive.at_least) calls for more ranges, in increasing order.

The factory runs each time its range is entered, so the content starts afresh. Text typed in a
field is lost when the width crosses a breakpoint.

## Keep one content across widths

To keep state, pass a single factory that takes a signal for the current range. It runs once,
and the content reads `range().index` to change its arrangement:

```cpp
--8<-- "docs/snippets/how-to/adaptive.cpp:one_content"
```

The index is 0 below the first breakpoint, 1 from the first, and so on. Here the name and address
stack when the card is narrow and sit side by side when it's wide, while the notes keep their
text and caret.

Style functions inside an adaptive can read the range too, with
[`aqr::inherited<aqr::adaptive_range>()`](../api/widgets/inherited.md#inherited).

## How the width is chosen

An adaptive takes the width its parent offers, whatever its content's size, and then picks the
range. Its range changes before the next frame is drawn, so the old arrangement never shows at
the new width.

In a row, it asks for no width of its own and stretches into the space the other children leave.
Set [`.min_width(w)`](../api/widgets/adaptive.md#adaptive.min_width) to keep at least `w`.

## Full program

??? example "docs/snippets/how-to/adaptive.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/adaptive.cpp"
    ```
