# 5. Polish

To finish, the app gets a message when the list is empty, a dark mode switch, and a title that
shows the number of tasks.

## A message for the empty list

```cpp
--8<-- "docs/snippets/tutorial/step5.cpp:empty"
```

[`aqr::when`](../api/widgets/when.md#when) shows its content while the condition is true. The content factory receives
`shown`, an animated value that moves between 0 and 1 as the content appears and disappears.
Here it drives the opacity, so the message fades in and out over 200 ms instead of popping. Add
`using namespace std::chrono_literals;` for the `200ms` literal.

## Dark mode

Add a signal for the switch:

```cpp
--8<-- "docs/snippets/tutorial/step5.cpp:dark-signal"
```

Put the switch beside the count, and the message above the list:

```cpp
--8<-- "docs/snippets/tutorial/step5.cpp:content"
```

Then let the window's theme follow the switch, and its title follow the model:

```cpp
--8<-- "docs/snippets/tutorial/step5.cpp:window"
```

A window normally follows the desktop's light or dark preference. Passing [`.theme()`](../api/widgets/window.md#window.theme) a lambda
replaces that with your own choice, and the whole window restyles when `dark` changes. The title
works the same way as any other text: give it a lambda and it updates.

## The complete program

??? example "step5.cpp"
    ```cpp
    --8<-- "docs/snippets/tutorial/step5.cpp"
    ```

## Where to go next

- [Show large lists](../how-to/show-large-lists.md) covers moving, updating and scrolling to items.
- [Customize the theme](../how-to/customize-the-theme.md) goes past light and dark.
- [Run background work](../how-to/run-background-work.md) keeps the window responsive while
  slow work runs, such as loading tasks from a file.
- [Write a custom widget](../how-to/write-a-custom-widget.md) builds a control of your own when
  none of the built-in ones fits.
- [The reactive model](../explanation/reactive-model.md) explains what happens behind signals,
  and when to use `when`, `dynamic` and `each`.
- The gallery example shows most controls in one program:
  `cmake --build build --target gallery`.
