# Show tables and grids

[`aqr::table`](../api/controls/table.md#table) shows items in rows under column headers. [`aqr::grid_view`](../api/controls/grid_view.md#grid_view) shows them as tiles that
wrap to the width of the view. Both create cells only for the items in view, like
[`aqr::list`](show-large-lists.md). The code comes from
[`docs/snippets/how-to/table.cpp`](#full-program), a small book catalog.

## Give each item a key

Both views take the items and a function that returns a stable key for each one. Selection and
activation report keys, not indexes, so they stay correct when the rows are sorted or change.

```cpp
--8<-- "docs/snippets/how-to/table.cpp:data"
```

Give the item type an `operator==`, so that setting an item to an equal value doesn't rebuild
its cells.

## Define the columns

A [`table_column<T>`](../api/controls/table.md#table_column) has a header title and a factory that builds one cell from the item's
signal:

```cpp
--8<-- "docs/snippets/how-to/table.cpp:columns"
```

Size and place each column with modifiers:

| To | Call |
| --- | --- |
| start at a fixed width | [`.width(180)`](../api/controls/table.md#table_column.width) |
| keep the width in a signal the user's resizing updates | [`.width(signal)`](../api/controls/table.md#table_column.width) |
| limit resizing | [`.min_width(w)`](../api/controls/table.md#table_column.min_width), [`.max_width(w)`](../api/controls/table.md#table_column.max_width) |
| share the extra space | [`.stretch(weight)`](../api/controls/table.md#table_column.stretch) |
| align the cells | [`.alignment(aqr::cross_alignment::end)`](../api/controls/table.md#table_column.alignment) |
| show or hide the column | [`.visible(source)`](../api/controls/table.md#table_column.visible) |
| add a header tooltip, icon or menu | [`.header_tooltip(...)`](../api/controls/table.md#table_column.header_tooltip), [`.header_icon(...)`](../api/controls/table.md#table_column.header_icon), [`.header_menu(...)`](../api/controls/table.md#table_column.header_menu) |

The user resizes a column by dragging the edge of its header.

## Sort the rows

A header click asks for a sort: ascending on the first click, then descending. The table
doesn't reorder the rows itself. It writes the request to a `signal<std::optional<table_sort>>`,
and your row source reads that signal and returns the rows in order:

```cpp
--8<-- "docs/snippets/how-to/table.cpp:sort"
```

[`table_sort`](../api/controls/table.md#table_sort) holds the `column` index and the `order`. Because `sorted` reads `order()`, the
rows update on every header click.

Columns are sortable by default, so a table must have [`.sort(...)`](../api/controls/table.md#table.sort). Turn sorting off for a
column with [`.sortable(false)`](../api/controls/table.md#table_column.sortable).

## Build the table

Pass the row source, the key function and the columns, then bind the sort and the selection:

```cpp
--8<-- "docs/snippets/how-to/table.cpp:table"
```

- [`.selection`](../api/controls/table.md#table.selection) takes a `signal<std::optional<Key>>` for one selected row, or a
  `signal<std::vector<Key>>` for several. With a vector, Ctrl-click adds rows and Shift-click
  selects a range.
- [`.on_activate`](../api/controls/table.md#table.on_activate) runs on a double-click or Enter, with the row's key.

The table has more options:

| To | Call |
| --- | --- |
| move between cells with the arrow keys | [`.cell_focus(true)`](../api/controls/table.md#table.cell_focus) |
| keep the column order in a signal | [`.column_order(signal)`](../api/controls/table.md#table.column_order) |
| color rows by item or state | [`.row_background(function)`](../api/controls/table.md#table.row_background) |
| scroll a row into view | [`.scroll_to_index(index)`](../api/controls/table.md#table.scroll_to_index) |
| add a menu on right-click | [`.context_menu(aqr::menu(...))`](../api/widgets/widget.md#widget.context_menu), then read [`context_target()`](../api/controls/table.md#table.context_target) |

A table also accepts an [`aqr::list_model<T>`](../api/widgets/list_model.md#list_model) in place of the row source and key function. The
model's own keys are then used.

## Show tiles in a grid

A [`grid_view`](../api/controls/grid_view.md#grid_view) takes the items, a key, and a factory that builds a tile. The factory also gets a
[`signal<grid_item_state>`](../api/controls/grid_view.md#grid_item_state), with `selected`, `hovered` and `current` for the item the arrow keys
move from:

```cpp
--8<-- "docs/snippets/how-to/table.cpp:grid"
```

- [`grid_view_style::item_width`](../api/controls/grid_view.md#grid_view_style.item_width) sets the least width of a tile. Tiles widen to fill each row,
  and the number of columns follows the width of the view. Limit it with [`.columns(min, max)`](../api/controls/grid_view.md#grid_view.columns).
- [`.type_ahead`](../api/controls/grid_view.md#grid_view.type_ahead) returns the text that typing matches, so typing "Ki" moves to *Kindred*.
- `.on_activate` runs on a double-click or Enter. Add [`.activate_on_single_click()`](../api/controls/grid_view.md#grid_view.activate_on_single_click) to run it on
  one click.

The grid and the table in the snippet share the `selected` signal, so selecting a book in one
selects it in the other.

## Full program

??? example "docs/snippets/how-to/table.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/table.cpp"
    ```
