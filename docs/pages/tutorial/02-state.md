# 2. State

The interface needs to change when something happens. In AquariTK you don't update widgets
directly. You change a *signal*, and everything that reads it updates by itself.

Replace the body of `main` up to the window with this:

```cpp
--8<-- "docs/snippets/tutorial/step2.cpp:state"
```

Add `import std;` below `import aqr;`, since the code now uses `std::format`.

## What changed

- `aqr::signal added = 0;` creates a signal holding an `int`. A signal is a shared handle: copying it
  into a lambda gives the lambda access to the same value, not a copy of it.
- The label now takes a lambda instead of a string. AquariTK calls it to get the text, notes that it
  read `added()`, and calls it again whenever `added` changes.
- [`button(...).on_click(...)`](../api/controls/button.md#button.on_click) runs the handler when the button is pressed. `added += 1` changes the
  signal, which updates the label.
- [`aqr::column`](../api/widgets/container.md#column) stacks its children vertically. [`.spacing(8)`](../api/widgets/container.md#column.spacing) puts 8 logical pixels between them, and
  [`.padding(...)`](../api/widgets/widget.md#widget.padding) keeps them away from the window edge.

Run it and press the button: the count goes up.

!!! note "Reading a signal"
    `added()` reads the value. Reading it inside a lambda that AquariTK calls, as the label does,
    subscribes that lambda to changes. Reading it inside a click handler doesn't subscribe anything;
    it just returns the current value.

[Next: Input and layout](03-input-and-layout.md){ .md-button }
