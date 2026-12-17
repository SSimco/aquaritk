# Accessibility

Screen readers and other assistive technology don't see pixels. They read a tree of objects, each
with a role, a name, a state and the actions it supports. AquariTK builds that tree from your
elements and keeps it up to date, so most applications get accessibility from the controls they
use and add only names and descriptions.

## From elements to the accessibility tree

Each widget can describe itself as an `a11y::node`: a role such as button, checkbox or slider, a
name, a value, and the actions it accepts. The controls do this for you. A checkbox reports its
checked state, a slider its range, a text field its text and caret, and a list its rows with
their positions.

Containers such as [`row`](../api/widgets/container.md#row) and [`column`](../api/widgets/container.md#column) don't describe themselves, so they don't appear in the tree.
Their children appear under the nearest ancestor that does. Hidden and [`inert`](../api/widgets/widget.md#widget.inert) elements are left
out.

When a signal changes what a widget reports, the widget's description updates with it. The tree
is sent to the platform's accessibility service:

- AT-SPI on Linux, under Wayland and X11, read by Orca and other Linux tools.
- UI Automation on Windows, read by Narrator, NVDA and JAWS.

The platform service also sends requests back, such as "click this button" or "set this
slider to 40". The widget carries them out as if the user had done it.

## Where names come from

A screen reader announces an element by its name and role, as in "Save, button". AquariTK finds
the name in this order, and the last one that applies wins:

1. what the widget reports itself, such as a button's text or a checkbox's text;
2. [`.accessible_name(text)`](../api/widgets/widget.md#widget.accessible_name);
3. [`.labelled_by(label)`](../api/widgets/widget.md#widget.labelled_by), which uses the text of one or more labels in the same window.

For a focusable or clickable element that still has no name, the text of its content is used, so
a button whose content is a row with an icon and a label is named by the label. A tooltip is
used as the name when there is none, and as the description otherwise.

Give a name to anything the user can reach that has no text: icon buttons, fields with a label
beside them, and custom drawn elements that take focus.

## What applications add

| Modifier | Use |
| --- | --- |
| [`accessible_name(text)`](../api/widgets/widget.md#widget.accessible_name) | names an element that has no visible text |
| [`labelled_by(label...)`](../api/widgets/widget.md#widget.labelled_by) | names a field after its visible label, and links the two |
| [`accessible_description(text)`](../api/widgets/widget.md#widget.accessible_description) | adds detail, read after the name, such as an error message |
| [`accessible_role(role)`](../api/widgets/widget.md#widget.accessible_role) | gives a role to a plain element that you made focusable |
| [`accessible_announcement(text)`](../api/widgets/widget.md#widget.accessible_announcement) | asks the screen reader to read the text when it changes |
| [`accessible_locale(locale)`](../api/widgets/widget.md#widget.accessible_locale) | sets the language of an element's text, when it differs from the application's |

All of them take a value or a function, so they can follow signals.

Use [`accessible_announcement`](../api/widgets/widget.md#widget.accessible_announcement) for results that appear away from the focus, such as "Saved" or
"3 results found".

## Keyboard access

Assistive technology relies on keyboard access. Every control can be reached with Tab and used
with the keyboard. For your own elements, see [input and focus](input-and-focus.md).

## Custom widgets

A custom widget describes itself by overriding [`describe_accessibility`](../api/widgets/widget_node.md#widget_node.describe_accessibility), and carries out requests
in [`accessibility_action`](../api/widgets/widget_node.md#widget_node.accessibility_action). Call [`invalidate_accessibility()`](../api/widgets/widget_node.md#widget_node.invalidate_accessibility) when the description changes. The
[custom widget guide](../how-to/write-a-custom-widget.md) walks through an example.

A [`draw`](../api/widgets/draw.md#draw) element has no description of its own. If it shows information, give it a name with
`accessible_name`, and a role with [`accessible_role`](../api/widgets/widget.md#widget.accessible_role) if it takes focus.
