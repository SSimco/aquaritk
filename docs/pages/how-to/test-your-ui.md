# Test your UI

Most of an AquariTK app can be tested without opening a window: the signals that hold its state, the
elements built from them, and the actions of buttons and menus. Such tests run on a build machine
with no display. The code comes from [`docs/snippets/how-to/testing.cpp`](#full-program), a plain
program that returns non-zero when a check fails.

## Set up the tests

Any test framework works, such as Catch2 or GoogleTest. The snippet uses a small `check` function
so it needs none:

```cpp
--8<-- "docs/snippets/how-to/testing.cpp:check"
```

```cpp
--8<-- "docs/snippets/how-to/testing.cpp:main"
```

Link the test program to `aqr::aqr` and register it with CTest, like any other test.

## Test state

Signals and models work outside a window. Write to them, then read the result:

```cpp
--8<-- "docs/snippets/how-to/testing.cpp:model"
```

[`computed`](../api/core/signal.md#computed) values and effects don't run the moment a signal changes. They run in a batch, when
the event loop calls [`aqr::flush_updates()`](../api/core/signal.md#flush_updates) after each event. A test has no event loop, so call
[`flush_updates`](../api/core/signal.md#flush_updates) yourself after writing signals and before reading anything derived from them.

## Test a view

Build the elements as the app does, act on them, and read what they show. [`click()`](../api/controls/button.md#button.click) runs a
button's action as a real click would, and does nothing while the button is disabled:

```cpp
--8<-- "docs/snippets/how-to/testing.cpp:view"
```

[`describe()`](../api/widgets/widget.md#element.describe) returns an outline of an element and its children, such as
`column(8)[label("Count: 2"), button("Add")]`. Compare it with the outline you expect, or look for
a part with `contains`. Your own widgets appear in it as their [`inspect`](../api/widgets/widget_node.md#widget_node.inspect) override describes them.

To act on a control, keep a handle to it. Here `counter_view` takes the button from the test, so
the test can click it. Elements are cheap handles, so passing them around costs nothing.

Menu items have `click()` too. A [`menu_check`](../api/controls/menu.md#menu_check) toggles its signal and a [`menu_radio`](../api/controls/menu.md#menu_radio) selects its
value:

```cpp
--8<-- "docs/snippets/how-to/testing.cpp:menu"
```

## Test sizes

[`measure(scale)`](../api/widgets/widget.md#element.measure) returns the size an element asks for, in logical pixels, at a display scale:

```cpp
--8<-- "docs/snippets/how-to/testing.cpp:size"
```

Text sizes depend on the fonts installed, so compare against limits rather than exact numbers.

## What needs a window

Keyboard focus, pointer input, popups and the window's own state, such as its size, exist only in
a running window. Test the code they call instead: put the work of a handler in a function and
test that function, or test the signal the control writes to.

For everything else, the [inspector](inspect-a-running-app.md) shows the same outlines and
properties in a running app.

## Full program

??? example "docs/snippets/how-to/testing.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/testing.cpp"
    ```
