# Style and edit text

This guide covers text shown by labels, from one style for the whole label to styled spans and
links, and the two multi-line editors. The code comes from
[`docs/snippets/how-to/text.cpp`](#full-program).

## Style a label

[`label_style`](../api/widgets/label.md#label_style) sets the text for the whole label. Modifiers control how it fits its width:

```cpp
--8<-- "docs/snippets/how-to/text.cpp:label"
```

A label breaks lines only at `\n` unless you call [`.wrap()`](../api/widgets/label.md#label.wrap), which also breaks long lines to
fit the width. Then:

| To | Call |
| --- | --- |
| limit the number of lines | [`.max_lines(n)`](../api/widgets/label.md#label.max_lines) |
| cut text that doesn't fit | [`.overflow(aqr::text_overflow::ellipsis)`](../api/widgets/label.md#label.overflow), or `start_ellipsis`, `middle_ellipsis`, `clip` |
| scroll a cut line on hover or focus | [`.marquee()`](../api/widgets/label.md#label.marquee) |
| align the lines | [`.alignment(aqr::text_alignment::center)`](../api/widgets/label.md#label.alignment), `end` or `justify` |
| let the user select and copy | [`.selectable()`](../api/widgets/label.md#label.selectable) |

[`text_style`](../api/widgets/widget.md#text_style) has `family`, `size`, `fill`, `weight` and `italic`. Fields you leave unset come
from the theme.

## Mix styles in one label

Pass several parts to [`aqr::label`](../api/widgets/label.md#label). Plain strings take the label's style, and [`aqr::text(...)`](../api/widgets/rich_text.md#text)
makes a span you can style:

```cpp
--8<-- "docs/snippets/how-to/text.cpp:spans"
```

A span has [`.bold()`](../api/widgets/rich_text.md#text_span.bold), [`.italic()`](../api/widgets/rich_text.md#text_span.italic), [`.weight(w)`](../api/widgets/rich_text.md#text_span.weight), [`.family(name)`](../api/widgets/rich_text.md#text_span.family), [`.scale(factor)`](../api/widgets/rich_text.md#text_span.scale),
[`.fill(color)`](../api/widgets/rich_text.md#text_span.fill), [`.background(color)`](../api/widgets/rich_text.md#text_span.background), [`.underline()`](../api/widgets/rich_text.md#text_span.underline) and [`.strikethrough()`](../api/widgets/rich_text.md#text_span.strikethrough).

[`aqr::link(text, uri)`](../api/widgets/rich_text.md#link) opens the address in the browser. `aqr::link(text, function)` calls the
function instead. Links can be reached with Tab and activated with Enter.

To place an image in a line, use [`inline_icon(content)`](../api/widgets/rich_text.md#inline_icon), which matches the text's size and color,
or [`inline_picture(content, size)`](../api/widgets/rich_text.md#inline_picture), which keeps the image's colors.

## Write styled text as markup

When styled text comes from a string, such as a translation, write it as Markdown and convert
it with [`aqr::markup`](../api/widgets/markup.md#markup):

```cpp
--8<-- "docs/snippets/how-to/text.cpp:markup"
```

Markup supports `**bold**`, `*italic*`, `__underline__`, `~~strikethrough~~`, `` `code` `` and
`[links](https://example.com)`. A link to `#name` calls the function named `name` in the
[`markup_actions`](../api/widgets/markup.md#markup_actions) map. Images use `![description](name)`, with the spans passed in a
[`markup_images`](../api/widgets/markup.md#markup_images) map as a third argument.

Markers that don't pair up, such as `2 * 3`, stay as they are, and a backslash escapes a marker.

## Edit plain text

[`aqr::text_area`](../api/controls/text_area.md#text_area) edits text over several lines, and writes it to a string signal:

```cpp
--8<-- "docs/snippets/how-to/text.cpp:text_area"
```

`min_rows` and `max_rows` set the height in lines. Past `max_rows`, the area scrolls. Long
lines wrap; [`.wrap(false)`](../api/controls/text_area.md#text_area.wrap) keeps them whole and scrolls sideways instead.

| To | Call |
| --- | --- |
| show a hint while empty | [`.placeholder(text)`](../api/widgets/text_editor.md#text_editor_widget.placeholder) |
| prevent changes | [`.read_only()`](../api/widgets/text_editor.md#text_editor_widget.read_only) |
| react to each change | [`.on_change(function)`](../api/widgets/text_editor.md#text_editor_widget.on_change) |
| reject some input | [`.filter(function)`](../api/widgets/text_editor.md#text_editor_widget.filter) |
| select text | [`.select(anchor, caret)`](../api/widgets/text_editor.md#text_editor_widget.select) |

## Edit styled text

[`aqr::rich_text_area`](../api/controls/rich_text_area.md#rich_text_area) edits a [`styled_text`](../api/widgets/rich_text.md#styled_text): the text and the ranges styled in it. A
[`rich_text_controller`](../api/controls/rich_text_area.md#rich_text_controller) reads and changes the formatting at the caret, so toolbar buttons can
follow it:

```cpp
--8<-- "docs/snippets/how-to/text.cpp:rich_text_area"
```

Ctrl+B, Ctrl+I and Ctrl+U toggle bold, italic and underline. The controller also sets the
family, weight, scale, color and background, and [`clear_formatting()`](../api/controls/rich_text_area.md#rich_text_controller.clear_formatting) removes them. It changes
the selection, or the text typed next when nothing is selected.

[`to_rich_text()`](../api/widgets/rich_text.md#styled_text.to_rich_text) turns the styled text into spans a label can show.

## Full program

??? example "docs/snippets/how-to/text.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/text.cpp"
    ```
