# Navigate between pages

A [`navigation_manager`](../api/widgets/navigation.md#navigation_manager) keeps a history of pages, like a browser: opening a page pushes it, and Back
returns to the one before. The code comes from
[`docs/snippets/how-to/navigation.cpp`](#full-program), a small mail reader.

## Define a type for each page

Each kind of page has a route type. Its fields are what the page needs to show, such as the
number of a message:

```cpp
--8<-- "docs/snippets/how-to/navigation.cpp:routes"
```

The types must differ and be copyable.

## Create the manager

Pass the first route and one factory for each route type. A factory takes the route and returns
the page:

```cpp
--8<-- "docs/snippets/how-to/navigation.cpp:manager"
```

The manager works out its route types from the factories. A factory that opens other pages
takes the manager as a second parameter, as both do here. One that doesn't can take only the
route.

[`manager.navigate(route)`](../api/widgets/navigation.md#navigation_manager.navigate) pushes a page. The route can be any of the manager's types.

## Go back

[`back()`](../api/widgets/navigation.md#navigation_manager.back) removes the current page and shows the one before. At the first page it does nothing
and returns `false`:

```cpp
--8<-- "docs/snippets/how-to/navigation.cpp:back"
```

[`can_go_back()`](../api/widgets/navigation.md#navigation_manager.can_go_back) and [`history_size()`](../api/widgets/navigation.md#navigation_manager.history_size) read the history, so the button above enables itself when
there's a page to go back to. [`current()`](../api/widgets/navigation.md#navigation_manager.current) returns the current route as a `std::variant` of the
route types.

## Show the pages

[`aqr::navigation`](../api/widgets/navigation.md#navigation) shows the current page:

```cpp
--8<-- "docs/snippets/how-to/navigation.cpp:view"
```

[`navigation_transition`](../api/widgets/navigation.md#navigation_transition) can be `none`, `fade` or `slide`. A slide moves forward when you open a
page and backward when you go back. Pass a [motion](animate-changes.md) as the second argument
to change its timing.

Pages in the history keep their state. Type a reply on message 1, open message 2, then press
Back, and the reply is still there. A page removed by `back()` is discarded, and opening the
same route again makes a new page.

## Full program

??? example "docs/snippets/how-to/navigation.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/navigation.cpp"
    ```
