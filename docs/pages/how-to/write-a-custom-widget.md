# Write a custom widget

When no control fits and [`draw`](draw-custom-graphics.md) isn't enough, because the element needs
keyboard focus, a style, or a screen reader description, write a widget. This guide builds a star
rating that the user sets by clicking or with the arrow keys. The code comes from
[`docs/snippets/how-to/rating.cpp`](#full-program).

A widget has two parts:

- A **node**, derived from [`styled_widget_node<Style>`](../api/widgets/widget_node.md#styled_widget_node), that measures, paints, and handles input.
  It lives as long as the widget is part of a window.
- A **handle**, derived from [`styled_widget<Self, Style>`](../api/widgets/widget.md#styled_widget), that applications create and pass
  around. It owns a node and provides [`.style(...)`](../api/widgets/widget.md#styled_widget.style), [`.disabled(...)`](../api/widgets/widget.md#widget.disabled), [`.accessible_name(...)`](../api/widgets/widget.md#widget.accessible_name)
  and the other modifiers that every widget has.

## Define the style

The style holds what the user can change. Leave the colors empty, and fill them from the theme in
a [`resolve_style`](../api/widgets/widget.md#resolve_style) function in the same namespace as the style:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:style"
```

AquariTK finds `resolve_style` by argument-dependent lookup and calls it whenever the theme
changes. Inside the node, [`style()`](../api/widgets/widget_node.md#styled_widget_node.style) returns the resolved style, so every color is set.

## Write the node

The node holds the widget's state. This one holds a [`binding<int>`](../api/core/signal.md#binding) for the rating, so the
application can pass a signal or any getter and setter pair:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:node-head"
```

[`paint`](../api/widgets/widget_node.md#widget_node.paint) isn't tracked the way a `draw` painter is, so the constructor adds an effect that reads the
value and asks for a repaint and a new accessibility description when it changes. Effects added
with [`add_effect`](../api/widgets/widget_node.md#widget_node.add_effect) run while the widget is in a window.

To name the widget in the debugging inspector and in [`describe()`](../api/widgets/widget.md#element.describe), override [`inspect`](../api/widgets/widget_node.md#widget_node.inspect):

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:inspect"
```

This is optional. Without it, the widget shows as "widget", with its children.

### Measure

The layout asks for the width first, then for the height at a given width. Each answer is an
[`axis_constraints`](../api/layout/flex.md#axis_constraints) with a minimum, preferred and maximum size:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:measure"
```

A rating is the same size whatever space it gets, so all three are equal. See the
[layout model](../explanation/layout-model.md) for how a container shares out space.

### Paint

[`content_bounds()`](../api/widgets/widget_node.md#widget_node.content_bounds) is the area the layout gave the widget, minus its padding:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:paint"
```

[`paint_focus_ring`](../api/widgets/widget_node.md#widget_node.paint_focus_ring) draws the theme's focus ring when the widget has focus and the user is using
the keyboard.

### Handle input

A widget gets keyboard focus only if [`focusable()`](../api/widgets/widget_node.md#widget_node.focusable) returns true. Then Tab reaches it, and it
receives key events in [`on_key`](../api/widgets/widget_node.md#widget_node.on_key). Return true from a handler to take the event:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:input"
```

Other hooks you can override include [`on_focus_change`](../api/widgets/widget_node.md#widget_node.on_focus_change) and [`on_scroll`](../api/widgets/widget_node.md#widget_node.on_scroll), and [`on_text_input`](../api/widgets/widget_node.md#widget_node.on_text_input) for
typed text. See [input and focus](../explanation/input-and-focus.md).

### Describe it to screen readers

[`describe_accessibility`](../api/widgets/widget_node.md#widget_node.describe_accessibility) fills in the node that screen readers see. A rating behaves like a
slider, so it uses that role and reports its value as a range. [`accessibility_action`](../api/widgets/widget_node.md#widget_node.accessibility_action) carries out
requests from assistive technology, such as setting the value:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:accessibility"
```

The name comes from the handle's `.accessible_name(...)` or [`.labelled_by(...)`](../api/widgets/widget.md#widget.labelled_by), so the node
doesn't set it. See [accessibility](../explanation/accessibility.md).

### Change the value

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:set"
```

Setting the value can remove this widget, for example when the application shows something else
for some ratings. [`keep_alive()`](../api/widgets/widget_node.md#widget_node.keep_alive) keeps the node alive until `set` returns.

## Write the handle

The handle creates the node and passes it to `styled_widget`:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:handle"
```

## Use it

The widget now works like any control:

```cpp
--8<-- "docs/snippets/how-to/rating.cpp:use"
```

## A larger example

The gallery's Theming page has a Material-style slider in `examples/gallery/theming.cpp`. It adds
animation, dragging, hover and pressed states, and value labels, in about 500 lines.

## Full program

??? example "docs/snippets/how-to/rating.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/rating.cpp"
    ```
