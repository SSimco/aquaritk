# Input and focus

This page explains where pointer, keyboard and text input go, how keyboard focus moves, and in
what order a key press reaches widgets, handlers and shortcuts. The how-to guides on
[menus and shortcuts](../how-to/add-menus-and-shortcuts.md) and
[custom widgets](../how-to/write-a-custom-widget.md) put this to use.

## Pointer input goes to the widget under the pointer

When the pointer moves, presses or scrolls, AquariTK finds the widgets under it, from the
innermost one out to the window. The innermost widget is offered the event first. If its handler
returns false, the next one out is asked, and so on until one returns true.

The widget that takes a press keeps the pointer until the button is released. It receives the
moves and the release even when the pointer leaves it, which is what makes dragging work. If the
widget goes away during the drag, it receives a cancel event instead.

A left press also moves keyboard focus to the nearest focusable widget under the pointer, or
clears focus when there is none. A right press opens the nearest context menu.

Applications handle pointer events with [`.on_mouse(handler)`](../api/widgets/widget.md#widget.on_mouse) and touch with [`.on_touch(handler)`](../api/widgets/widget.md#widget.on_touch).
Custom widgets override [`on_mouse`](../api/widgets/widget_node.md#widget_node.on_mouse).

## Keyboard input goes to the focused widget

Each window has at most one focused widget. Only widgets that can take focus get it: the
controls, custom widgets whose [`focusable()`](../api/widgets/widget_node.md#widget_node.focusable) returns true, and any widget with [`.focusable()`](../api/widgets/widget.md#widget.focusable).
Disabled, hidden and [`inert`](../api/widgets/widget.md#widget.inert) widgets can't take focus.

Tab moves focus to the next focusable widget in the order they appear in the element tree, and
Shift+Tab moves it back. Some groups, such as a row of tabs, are a single Tab stop and use the
arrow keys inside. A widget that needs Tab for itself, such as a text area that inserts
tabs, returns true from [`uses_tab()`](../api/widgets/widget_node.md#widget_node.uses_tab), and then Ctrl+Tab moves focus out of it.

To move focus from code, call [`.focus()`](../api/widgets/widget.md#element.focus) on the element.

The focus ring shows only after keyboard use. Clicking a button focuses it without a ring, and
the next key press shows the ring again.

## The order a key press takes

A key press goes through these steps and stops at the first one that uses it:

1. An open popup or menu.
2. The window's [`.on_key(handler)`](../api/widgets/widget.md#widget.on_key).
3. The focused widget, then each widget containing it, out to the window. Each one's
   `.on_key(handler)` is asked first, then its own key handling.
4. Tab and Shift+Tab, to move focus.
5. The Menu key or Shift+F10, to open the focused widget's context menu.
6. Shortcuts in the window: those added with [`.on_shortcut`](../api/widgets/widget.md#widget.on_shortcut) and the menu bar's items.
7. Shortcuts with `shortcut_scope::application` in the application's other windows.

Because the focused widget comes before shortcuts, a text field's Ctrl+Z undoes typing even when
the Edit menu has an Undo with the same shortcut. When focus is elsewhere, the menu's Undo runs.

A [`key_event`](../api/platform/input.md#key_event) carries both `key`, the key as the current keyboard layout names it, and `code`, the
physical key. Use `key` for shortcuts and commands, so Ctrl+Z works on every layout. Use `code`
for game-style controls that depend on where a key sits.

## Text input goes through the input method

Key events are for commands. Typed text arrives separately, as [`text_input_event`](../api/platform/input.md#text_input_event)s from the
platform's input method. This lets the input method compose characters, as for Chinese, Japanese
and Korean input, and show its candidates next to the caret.

The text controls handle this for you. A custom widget that edits text overrides
[`on_text_input`](../api/widgets/widget_node.md#widget_node.on_text_input), and reports its text and caret through [`input_method_state`](../api/widgets/widget_node.md#widget_node.input_method_state) so the input method
can position its window.
