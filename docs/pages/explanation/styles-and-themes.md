# Styles and themes

This page explains where a widget's appearance comes from: the theme that applies where it sits,
the style you give it, and how the two combine. It also covers what a style change costs. The
how-to guides on [customizing the theme](../how-to/customize-the-theme.md) and
[custom widgets](../how-to/write-a-custom-widget.md) put this to use.

## The theme is a value that flows down the tree

An [`aqr::theme`](../api/widgets/theme.md#theme) is a plain struct: semantic colors such as `background`, `text` and `accent`, the
font family and size, corner radius, border width, and timings such as the tooltip delay. It holds
no logic, so it can be copied, compared and built in code.

Each window has a theme, [`aqr::preferred_theme()`](../api/widgets/system_theme.md#preferred_theme) unless you set one. Every element inside reads
the theme of the nearest scope above it. [`aqr::themed(theme, content)`](../api/widgets/themed.md#themed) opens a new scope, so
one subtree can use another theme, such as a panel that is always dark.

The theme is held in a signal. When it changes, because the user switched the desktop to dark mode
or your code set a new one, each widget that read it updates. Nothing has to walk the tree or
notify controls one by one: the [reactive model](reactive-model.md) does it.

A theme can also hold `inactive_colors`, which replace `colors` while the window doesn't have
focus, as some desktops do. Widgets read the right set without knowing about it.

## A style says only what differs

Each styled widget has a style struct, such as [`button_style`](../api/controls/button.md#button_style) or [`label_style`](../api/widgets/label.md#label_style). Most of its fields
are optional, and an empty field means "use the theme". So `button_style{.background = red}`
changes the background and nothing else, and the rest still follows the theme, including when the
theme changes.

Before a widget uses its style, it resolves it. A [`resolve_style(style, theme)`](../api/widgets/widget.md#resolve_style) function fills each
empty field from the theme, so the widget's code always sees a complete style. AquariTK finds that
function by argument-dependent lookup, in the namespace of the style type. A custom widget's style
works the same way as the built-in ones, by defining its own `resolve_style` next to it.

Some sizes don't belong in the theme, which is shared by every widget. The bundled controls take
their heights, spacing and motion from a separate [`aqr::control_metrics`](../api/controls/control_metrics.md#control_metrics), which a style names as
its `theme_type`. `resolve_style` then receives both the theme and the metrics. Give a subtree
other metrics with [`aqr::provide`](../api/widgets/provide.md#provide), as you would a theme.

## Styles can be values or functions

[`.style(value)`](../api/widgets/widget.md#styled_widget.style) fixes the overrides. `.style(function)` makes them follow signals. The function
runs inside the theme's scope, so [`aqr::current_theme()`](../api/widgets/theme.md#current_theme) returns the theme that applies at that
widget, and other values provided above it can be read with [`aqr::inherited<T>()`](../api/widgets/inherited.md#inherited):

```cpp
--8<-- "docs/snippets/how-to/table.cpp:grid"
```

Here each tile's text color reads both the theme and the tile's selection. When either changes,
the function runs again and the widget gets a new resolved style. If the new style equals the old
one, nothing happens.

## Each change does only the work it needs

A change of style can affect a widget in different ways. A new text color only needs the widget
drawn again. A new font size changes the widget's size, so the layout has to run again, and its
parent and siblings may move.

Each style lists, in `paint_fields()`, the fields that only change how the widget is drawn. When a
style changes, AquariTK compares the old and new values. If only paint fields differ, the widget is
repainted. Otherwise layout runs as well. Hover effects, theme colors and selection highlights
fall in the first group, so they never cost a layout.

The same list decides what [animates](../how-to/animate-changes.md#animate-style-changes). With a
[`style_transition`](../api/widgets/widget.md#style_transition), paint fields blend from the old value to the new one over several frames,
while fields that affect size switch at once, since a size that changes every frame would run the
layout every frame.
