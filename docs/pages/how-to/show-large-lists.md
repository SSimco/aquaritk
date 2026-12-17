# Show large lists

[`aqr::list`](../api/widgets/list.md#list) creates rows only for the items in view, so a list of hundreds of thousands of items
starts and scrolls as quickly as a short one. This guide shows how to fill it, change items, and
move the view. The code comes from [`examples/large_list.cpp`](#full-program), which shows 500,000
items.

## Put the items in a model

Create an [`aqr::list_model`](../api/widgets/list_model.md#list_model) from a vector, then a list with a factory that builds one row:

```cpp
--8<-- "examples/large_list.cpp:model"
```

The factory receives the item's own [`signal<T>`](../api/core/signal.md#signal). Read the item inside a lambda, as the label
does, and only that row updates when the item changes.

Give the item type an `operator==`. Setting an item to a value equal to its current one then
does nothing.

## Change items

All changes go through the model, and the rows follow:

| To | Call |
| --- | --- |
| append | [`items.push_back(value)`](../api/widgets/list_model.md#list_model.push_back) |
| insert | [`items.insert(index, value)`](../api/widgets/list_model.md#list_model.insert) |
| replace | [`items.set(index, value)`](../api/widgets/list_model.md#list_model.set) |
| edit in place | [`items.update(index, [](T& value) { ... })`](../api/widgets/list_model.md#list_model.update) |
| remove | [`items.erase(index)`](../api/widgets/list_model.md#list_model.erase) or [`items.clear()`](../api/widgets/list_model.md#list_model.clear) |
| reorder | [`items.move(from, to)`](../api/widgets/list_model.md#list_model.move) |

`move` and `update` keep the item's signal, so a row that holds its own state, such as a text
field being edited, keeps that state.

To find the index of the item a row shows, compare signals with [`same_source`](../api/core/signal.md#signal.same_source), as the
[tutorial](../tutorial/04-a-list.md) does.

## Move the view

- [`entries.scroll_to_index(i)`](../api/widgets/list.md#list.scroll_to_index) brings item `i` to the top of the view.
- [`entries.scroll_to(offset)`](../api/widgets/list.md#list.scroll_to) sets the offset in logical pixels, and [`entries.offset()`](../api/widgets/list.md#list.offset) reads it.

## Row heights

Rows can have different heights. The list measures rows as they appear and estimates the rest
from the ones it has seen. If your rows have a known height, set it with
[`.estimated_item_height(h)`](../api/widgets/list.md#list.estimated_item_height), so the scroll bar is accurate from the start.

## Short lists

For a few dozen items that don't need their own scroll area, use [`aqr::each(model, factory)`](../api/widgets/each.md#each)
inside a [`column`](../api/widgets/container.md#column) instead. It creates every row and keeps them in the column's layout.

## Full program

??? example "examples/large_list.cpp"

    ```cpp
    --8<-- "examples/large_list.cpp"
    ```
