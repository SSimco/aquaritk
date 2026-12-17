# Customize the theme

A theme is a plain struct, [`aqr::theme`](../api/widgets/theme.md#theme), holding colors, fonts and metrics. Controls read it to fill
in any style you don't set yourself. The code comes from
[`docs/snippets/how-to/theme.cpp`](#full-program).

## Start from a built-in theme

[`aqr::light_theme()`](../api/widgets/theme.md#light_theme) and [`aqr::dark_theme()`](../api/widgets/theme.md#dark_theme) return complete themes. Copy one and change the
fields you care about:

```cpp
--8<-- "docs/snippets/how-to/theme.cpp:material"
```

`theme.colors` holds the semantic colors, such as `background`, `surface`, `text`, `accent` and
`error`. The other fields cover fonts (`font_family`, `font_size`), shapes (`corner_radius`,
`border_width`) and behavior (`tooltip_delay`, `scroll_line_step`). See `aqr::theme` in the
[API reference](../api/widgets/theme.md) for the full list.

## Apply it to a window

By default a window uses [`aqr::preferred_theme()`](../api/widgets/system_theme.md#preferred_theme), which follows the desktop's light or dark
setting, accent color and font scaling. To use your own theme, pass it to [`.theme()`](../api/widgets/window.md#window.theme). A value fixes
the theme, and a function that reads signals changes it at runtime:

```cpp
--8<-- "docs/snippets/how-to/theme.cpp:window"
```

The window restyles whenever `dark` changes.

To keep the desktop's preferences and only adjust them, start from
[`aqr::with_system_preferences(base)`](../api/widgets/system_theme.md#with_system_preferences), as described in
[Follow desktop settings](follow-desktop-settings.md).

## Apply it to part of a window

[`aqr::themed(theme, content)`](../api/widgets/themed.md#themed) gives one subtree its own theme, for example a preview panel or a
section that should always be dark. Like `.theme()`, it takes a value, a signal or a function:

```cpp
--8<-- "docs/snippets/how-to/theme.cpp:themed"
```

[`themed`](../api/widgets/themed.md#themed) paints nothing itself, so give the subtree a surface, as [`decorated`](../api/widgets/decorated.md#decorated) does here, if its
theme's background differs from the window's.

## Style one widget

To change one control without touching the theme, give it a style. Fields you leave unset still
come from the theme:

```cpp
--8<-- "docs/snippets/how-to/theme.cpp:style"
```

[`aqr::current_theme()`](../api/widgets/theme.md#current_theme) returns the theme that applies where the style is used. Calling it
inside the style function keeps the widget in step when the theme changes. To read that theme
after the style function returns, keep the signal from [`aqr::current_theme_signal()`](../api/widgets/theme.md#current_theme_signal).

## Full program

??? example "docs/snippets/how-to/theme.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/theme.cpp"
    ```
