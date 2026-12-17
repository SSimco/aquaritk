# Add menus and shortcuts

This guide adds a menu bar with keyboard shortcuts to a window, then covers context menus, menu
buttons and shortcuts without a menu. The code comes from
[`docs/snippets/how-to/menus.cpp`](#full-program), and `examples/menu_bar.cpp` has a larger menu
bar.

## Build the menu bar

A [`menu_bar`](../api/controls/menu.md#menu_bar) holds [`menu_bar_item`](../api/controls/menu.md#menu_bar_item)s, and each of those holds the items of one menu:

```cpp
--8<-- "docs/snippets/how-to/menus.cpp:bar"
```

The items you can use:

| Item | Does |
| --- | --- |
| [`menu_item(text).on_click(f)`](../api/controls/menu.md#menu_item.on_click) | runs `f` |
| [`menu_check(text, flag)`](../api/controls/menu.md#menu_check) | toggles a `signal<bool>` |
| [`menu_radio(text, choice, value)`](../api/controls/menu.md#menu_radio) | sets `choice` to `value`, and shows a mark while they're equal |
| [`submenu(text, items...)`](../api/controls/menu.md#submenu) | opens a nested menu |
| [`menu_separator()`](../api/controls/menu.md#menu_separator) | draws a divider |

Every item takes [`.shortcut(...)`](../api/controls/menu.md#menu_item.shortcut), [`.disabled(...)`](../api/widgets/widget.md#widget.disabled), and `menu_item` also takes [`.icon(...)`](../api/controls/menu.md#menu_item.icon).

## Attach it to the window

```cpp
--8<-- "docs/snippets/how-to/menus.cpp:attach"
```

F10 opens the first menu, and the arrow keys move between menus and items.

## Shortcuts

`aqr::shortcut{.key, .modifiers}` names a key and the modifiers that must be held. A menu item
shows its shortcut next to its text, and the shortcut runs the item while the window has focus,
even when the menu is closed.

The focused widget sees a key before any shortcut does. In the example, Ctrl+Z in the text
field undoes typing, and the Edit menu's Undo runs only when the text field doesn't have focus.

`key::plus` and other keys reached with Shift on some layouts are reported without Shift, so
write them without `.shift = true`, as the Zoom in item does.

## Shortcuts without a menu

[`.on_shortcut(keys, handler)`](../api/widgets/widget.md#widget.on_shortcut) adds a shortcut to any widget, which doesn't need focus:

```cpp
--8<-- "docs/snippets/how-to/menus.cpp:shortcut"
```

A shortcut works in the window that holds its widget. Pass `aqr::shortcut_scope::application` as
the third argument to make it work in all of the application's windows. Here F2 opens and closes
a tools window from any window:

```cpp
--8<-- "docs/snippets/how-to/menus.cpp:app-shortcut"
```

## Context menus and menu buttons

[`.context_menu(menu(...))`](../api/widgets/widget.md#widget.context_menu) opens a menu on right-click, or with the Menu key or Shift+F10 when the
widget or something inside it has focus:

```cpp
--8<-- "docs/snippets/how-to/menus.cpp:context-menu"
```

[`menu_button(text, items...)`](../api/controls/menu.md#menu_button) makes a button that opens a menu:

```cpp
--8<-- "docs/snippets/how-to/menus.cpp:menu-button"
```

## Full program

??? example "docs/snippets/how-to/menus.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/menus.cpp"
    ```
