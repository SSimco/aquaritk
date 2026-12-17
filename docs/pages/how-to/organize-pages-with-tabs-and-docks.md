# Organize pages with tabs and docks

Tabs show one page at a time. A dock places panels around the main content, and the user can drag
them to other edges or into windows of their own. The code comes from
[`docs/snippets/how-to/tabs.cpp`](#full-program).

## Show a fixed set of tabs

An [`aqr::tab`](../api/controls/tabs.md#tab) has a title and a factory that makes its page. Pass the tabs to [`aqr::tabs`](../api/controls/tabs.md#tabs) with a
signal for the selected index:

```cpp
--8<-- "docs/snippets/how-to/tabs.cpp:tabs"
```

A page is made the first time its tab is selected, and kept after that. A tab the user never
opens costs nothing.

`page` follows the user's clicks. Set it to switch tabs from code. [`.on_change(function)`](../api/controls/tabs.md#tabs.on_change) runs
when the selection changes, and [`.disabled(source)`](../api/widgets/widget.md#widget.disabled) on a tab keeps it from being selected.

## Let the user open and close tabs

When the tabs come from data, such as open documents, use [`aqr::keyed_tabs`](../api/controls/tabs.md#keyed_tabs). It takes the
selected key, the items, a key function and a factory that makes a [`tab`](../api/controls/tabs.md#tab) from an item:

```cpp
--8<-- "docs/snippets/how-to/tabs.cpp:keyed"
```

[`.closable()`](../api/controls/tabs.md#tab.closable) puts a close button on the tab. A click on it only asks: [`.on_close`](../api/controls/tabs.md#keyed_tabs.on_close) receives the
key, and your code decides whether to remove the item. Ask to save changes there, for example.
When the selected tab goes away, the next tab is selected, or the previous one if it was last.

To open a tab, add an item and set the selected key to it.

## Put panels in a dock

A [`dock_panel`](../api/controls/dock.md#dock_panel) has an id, a title and a factory for its content. The factory receives `true`
when the panel is in a window of its own:

```cpp
--8<-- "docs/snippets/how-to/tabs.cpp:panels"
```

Give each panel an id that doesn't change between versions of your app, without spaces. Saved
layouts refer to panels by id.

Pass the main content and the panels to [`aqr::dock`](../api/controls/dock.md#dock), and bind a [`dock_layout`](../api/controls/dock.md#dock_layout) that says where
each panel starts:

```cpp
--8<-- "docs/snippets/how-to/tabs.cpp:dock"
```

A layout has three areas, `start`, `end` and `bottom`, and each holds groups of panels shown as
tabs. `start` and `end` follow the layout direction, so `start` is on the right in a
right-to-left language. A panel the layout doesn't name isn't shown.

The user drags a panel's tab to join another group, to the edge of a group to make a new one, or
outside the dock to give it a window. Every move writes the new layout to the signal.

| To | Call |
| --- | --- |
| add buttons to a group's header while the panel is selected | [`.actions(factory)`](../api/controls/dock.md#dock_panel.actions) |
| set the size of a new area, group or window | [`.size({width, height})`](../api/controls/dock.md#dock_panel.size) |
| show a close button | `.closable()` |

A closed panel leaves the layout. To show it again, add its id back to the layout.

## Save and restore the layout

[`format_dock_layout`](../api/controls/dock.md#format_dock_layout) writes a layout as text, and [`parse_dock_layout`](../api/controls/dock.md#parse_dock_layout) reads it back:

```cpp
--8<-- "docs/snippets/how-to/tabs.cpp:save"
```

Store the text with your app's settings. `parse_dock_layout` returns an empty optional for text
it can't read, so a damaged settings file falls back to the default layout.

## Full program

??? example "docs/snippets/how-to/tabs.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/tabs.cpp"
    ```
