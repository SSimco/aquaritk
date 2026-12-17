# 3. Input and layout

Now let the user type a task. This step adds a text field with an "Add" button beside it.

```cpp
--8<-- "docs/snippets/tutorial/step3.cpp:input"
```

## What changed

- `draft` holds the text being typed. Passing it to [`aqr::text_input`](../api/controls/text_input.md#text_input) *binds* the field to it: typing
  writes to `draft`, and [`draft.set({})`](../api/core/signal.md#signal.set) clears the field. You never ask the field for its text.
- `add` is an ordinary lambda used in two places: the button's [`on_click`](../api/controls/button.md#button.on_click), and the field's
  [`on_submit`](../api/widgets/text_editor.md#text_editor_widget.on_submit), which runs when the user presses Enter.
- [`aqr::row`](../api/widgets/container.md#row) places its children side by side. By default every child gets its natural width.
  Wrapping the field in [`aqr::layout_item(...).stretch(1)`](../api/widgets/layout_item.md#layout_item.stretch) gives it the remaining space, so the
  field grows with the window and the button stays at its natural size.
- [`.placeholder()`](../api/widgets/text_editor.md#text_editor_widget.placeholder) shows hint text while the field is empty.

Type something and press Enter or click Add. The label shows what you added, and the field
clears.

So far the program only remembers the last task. Next you'll keep all of them.

[Next: A list](04-a-list.md){ .md-button }
