# Show web content

[`aqr::web_view`](../api/controls/web_view.md#web_view) shows a web page inside a window, clipped and layered like any other widget. The
page comes from a web engine. AquariTK provides one built on [Servo](https://servo.org), which is
experimental. The code comes from [`docs/snippets/servo/web_view.cpp`](#full-program).

## Build with the engine

The Servo engine is a separate library, built only when you turn on the `AQR_WITH_SERVO` option.
It works on Linux, and on Windows with MSVC:

```sh
cmake -B build -DAQR_WITH_SERVO=ON
```

Link your target to `aqr::web_servo` as well as `aqr::aqr`, and import `aqr.web.servo`.

## Create the engine

Create one engine when the app starts, on the UI thread, and share it between all web views:

```cpp
--8<-- "docs/snippets/servo/web_view.cpp:engine"
```

`create_servo_engine` returns the engine, or an error message if it can't start.

## Show a page

Pass the engine to `aqr::web_view`, with the address in [`.source`](../api/controls/web_view.md#web_view.source):

```cpp
--8<-- "docs/snippets/servo/web_view.cpp:view"
```

`.source` also accepts a function or a signal, and the view loads each address it gives. The page
exists while the view is shown.

A [`web_view_controller`](../api/controls/web_view.md#web_view_controller) drives the view and reads its state. Its reads are signals, so labels and
buttons follow the page:

```cpp
--8<-- "docs/snippets/servo/web_view.cpp:toolbar"
```

| To | Call |
| --- | --- |
| open an address | [`page.load(url)`](../api/controls/web_view.md#web_view_controller.load) |
| show HTML from a string | [`page.load_html(html, base_url)`](../api/controls/web_view.md#web_view_controller.load_html) |
| move through history | [`page.back()`](../api/controls/web_view.md#web_view_controller.back), [`page.forward()`](../api/controls/web_view.md#web_view_controller.forward), with [`can_go_back()`](../api/controls/web_view.md#web_view_controller.can_go_back) and [`can_go_forward()`](../api/controls/web_view.md#web_view_controller.can_go_forward) |
| reload or stop | [`page.reload()`](../api/controls/web_view.md#web_view_controller.reload), [`page.stop()`](../api/controls/web_view.md#web_view_controller.stop) |
| read the page | [`page.url()`](../api/controls/web_view.md#web_view_controller.url), [`page.title()`](../api/controls/web_view.md#web_view_controller.title), [`page.loading()`](../api/controls/web_view.md#web_view_controller.loading), [`page.progress()`](../api/controls/web_view.md#web_view_controller.progress) |

## Run JavaScript

[`page.evaluate(script, callback)`](../api/controls/web_view.md#web_view_controller.evaluate) runs JavaScript in the page and passes the result to the
callback as a string, or an error:

```cpp
--8<-- "docs/snippets/servo/web_view.cpp:script"
```

## Control what the page can do

Handlers decide what happens when a page asks for something. Without one, the view does what the
middle column says:

| Request | Without a handler | Handler |
| --- | --- | --- |
| following a link or redirect | allowed | [`.on_navigation`](../api/controls/web_view.md#web_view.on_navigation), return `false` to cancel |
| opening a new window | ignored | [`.on_new_window`](../api/controls/web_view.md#web_view.on_new_window) |
| a permission, such as the camera | denied | [`.on_permission`](../api/controls/web_view.md#web_view.on_permission) |
| a download | cancelled | [`.on_download`](../api/controls/web_view.md#web_view.on_download) |
| a file input | the desktop's file dialog | [`.on_file_request`](../api/controls/web_view.md#web_view.on_file_request) |
| `alert`, `confirm` or `prompt` | a popup over the view | [`.on_dialog`](../api/controls/web_view.md#web_view.on_dialog) |

[`.on_error`](../api/controls/web_view.md#web_view.on_error) reports an engine that couldn't make the page.

The Servo engine supports loading addresses and HTML, scripts, and mouse and keyboard input. It
doesn't yet pass messages between the page and the app, so [`.on_message`](../api/controls/web_view.md#web_view.on_message) and [`page.post`](../api/controls/web_view.md#web_view_controller.post) have no
effect with it.

## Full program

??? example "docs/snippets/servo/web_view.cpp"

    ```cpp
    --8<-- "docs/snippets/servo/web_view.cpp"
    ```
