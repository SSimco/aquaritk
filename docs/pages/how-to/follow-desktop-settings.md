# Follow desktop settings

AquariTK reads the desktop's appearance settings, such as dark mode, accent color, font and text
scale, and the default theme follows them. This guide shows how to read those settings in your own
code and keep them in a custom theme. The code comes from
[`docs/snippets/how-to/desktop_settings.cpp`](#full-program).

## Read the settings

[`aqr::system_preferences()`](../api/gui/preferences.md#system_preferences) holds each setting as a signal:

```cpp
--8<-- "docs/snippets/how-to/desktop_settings.cpp:read"
```

| Signal | Holds |
| --- | --- |
| `scheme` | `color_scheme::dark`, `light` or `no_preference`. [`dark()`](../api/gui/preferences.md#preferences.dark) checks for dark |
| `high_contrast` | whether the desktop asks for high contrast |
| `reduced_motion` | whether the desktop asks for less animation |
| `text_scale` | the factor by which text is enlarged, 1 by default |
| `accent` | the accent color, if the desktop has one |
| `font` | the desktop's font family and size, if it gives one |
| `palette` | the desktop's window, text, button and selection colors, if it gives them |
| `input` | the double-click interval, drag threshold and caret blink timing |

The signals change while the app runs, when the user changes a setting. Read them inside a lambda,
as the label does, and your code follows the change.

## React to a setting

The same works in styles. Here the card's border is thicker when the desktop asks for high
contrast:

```cpp
--8<-- "docs/snippets/how-to/desktop_settings.cpp:react"
```

For reduced motion, see [Animate changes](animate-changes.md#reduced-motion): animations already
finish at once, so most code needs no check.

## Keep the settings in your own theme

A window's default theme is [`aqr::preferred_theme()`](../api/widgets/system_theme.md#preferred_theme): the light or dark built-in theme, with the
desktop's accent, colors, font and text scale applied. When you make your own theme, pass it
through [`aqr::with_system_preferences`](../api/widgets/system_theme.md#with_system_preferences) to apply the same settings on top:

```cpp
--8<-- "docs/snippets/how-to/desktop_settings.cpp:theme"
```

Pass the function to the window with [`.theme(brand_theme)`](../api/widgets/window.md#window.theme). Because it reads `desktop.dark()` and
[`with_system_preferences`](../api/widgets/system_theme.md#with_system_preferences) reads the other signals, the window restyles when any of them change.

Leave `with_system_preferences` out when your app must look the same everywhere, such as for a
brand's fixed colors. See [Customize the theme](customize-the-theme.md) for the theme's fields.

## Full program

??? example "docs/snippets/how-to/desktop_settings.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/desktop_settings.cpp"
    ```
