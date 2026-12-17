# Build a form

This guide builds an order form with labelled fields, error messages and a submit button. The code
comes from [`docs/snippets/how-to/form.cpp`](#full-program).

## Hold the values in signals

Each field gets a signal for its value, plus two for the form itself: whether the user has tried
to submit, and the result to show:

```cpp
--8<-- "docs/snippets/how-to/form.cpp:state"
```

The delivery day is optional, so the date picker shows a placeholder until the user picks one.

## Write the checks

Each check is a lambda that returns an error message, or an empty string when the value is fine.
`valid` combines them:

```cpp
--8<-- "docs/snippets/how-to/form.cpp:validation"
```

The checks read signals, so anything that calls them updates when the user types.

## Lay out the fields

Each field is built on its own, then a [`grid`](../api/widgets/grid.md#grid) puts the labels in one column and the fields in the
next. `with_error` stacks a field above its error message:

```cpp
--8<-- "docs/snippets/how-to/form.cpp:fields"
```

Some fields to choose from:

| Value | Control |
| --- | --- |
| text | [`text_input`](../api/controls/text_input.md#text_input), [`password_input`](../api/controls/password_input.md#password_input), [`text_area`](../api/controls/text_area.md#text_area) |
| one of a list | [`select`](../api/controls/select.md#select), [`combobox`](../api/controls/select.md#combobox) (type to search), [`radio_group`](../api/controls/radio.md#radio_group) |
| on or off | [`checkbox`](../api/controls/checkbox.md#checkbox), [`toggle_switch`](../api/controls/toggle_switch.md#toggle_switch) (takes effect at once, like a setting) |
| several of a list | [`multi_select`](../api/controls/select.md#multi_select), a `checkbox` for each |
| number | [`number_input`](../api/controls/number_input.md#number_input), [`slider`](../api/controls/slider.md#slider) |
| date or time | [`date_picker`](../api/controls/date_picker.md#date_picker), [`time_picker`](../api/controls/time_picker.md#time_picker) |
| color | [`color_picker`](../api/controls/color_picker.md#color_picker) |

To show how far a task has got, rather than ask for a value, use a
[`progress_indicator`](../api/controls/progress.md#progress_indicator). `examples/fields.cpp` shows the list, number, date, time and color fields.

## Label the fields for screen readers

[`labelled_by(label)`](../api/widgets/widget.md#widget.labelled_by) makes the label's text the field's accessible name, so a screen reader says
"Name, edit text" when the field gets focus. When there is no visible label, set the name
with [`.accessible_name("...")`](../api/widgets/widget.md#widget.accessible_name).

[`accessible_description(error)`](../api/widgets/widget.md#widget.accessible_description) adds the current error message after the name, so a screen reader
user hears what is wrong when they reach the field.

## Show errors

The error text uses the theme's error color, and shows only after the first submit and only while
the check fails:

```cpp
--8<-- "docs/snippets/how-to/form.cpp:error-label"
```

Waiting for the first submit keeps empty fields from showing errors before the user has typed
anything.

## Submit

```cpp
--8<-- "docs/snippets/how-to/form.cpp:submit"
```

The result label below the button also sets [`.accessible_announcement(...)`](../api/widgets/widget.md#widget.accessible_announcement), so screen readers
on Linux read the confirmation aloud when it changes.

## Give the buttons the same width

Buttons are as wide as their text. To line them up, put them in one [`size_group`](../api/widgets/widget.md#size_group) with
[`.width_group(group)`](../api/widgets/widget.md#widget.width_group):

```cpp
--8<-- "docs/snippets/how-to/form.cpp:actions"
```

Every widget in the group takes the width of the widest, here Place order, even when the widgets
sit in different rows or containers of the same window. [`.height_group(group)`](../api/widgets/widget.md#widget.height_group) does the same
for heights.

## Disable the submit button

To disable the submit button until the form is valid, use
[`.disabled([valid] { return !valid(); })`](../api/widgets/widget.md#widget.disabled). Disabled buttons can't take focus, though, and give no
hint about what is missing, so showing errors on submit is usually friendlier.

## Full program

??? example "docs/snippets/how-to/form.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/form.cpp"
    ```
