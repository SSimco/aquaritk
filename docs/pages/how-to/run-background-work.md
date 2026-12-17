# Run background work

Signals and widgets belong to the UI thread. This guide moves slow work to another thread and sends
its results back, and uses timers for work that stays on the UI thread. The code comes from
[`docs/snippets/how-to/background.cpp`](#full-program).

## Make writers on the UI thread

A background thread can't write a signal directly. Instead, get the UI thread's scheduler and
make a [`ui_writer`](../api/core/scheduler.md#ui_writer) for each signal the work updates:

```cpp
--8<-- "docs/snippets/how-to/background.cpp:writers"
```

Make the writers on the UI thread, then copy them into the work. [`writer.set(value)`](../api/core/scheduler.md#ui_writer.set) and
[`writer.update([](T& value) { ... })`](../api/core/scheduler.md#ui_writer.update) queue the change, and the UI thread applies it on its
next pass. Both return false once the application has shut down.

## Start a task

[`start_task(work)`](../api/core/scheduler.md#start_task) runs `work` on a new thread and returns a [`task`](../api/core/scheduler.md#task). The work receives a
`std::stop_token`. Destroying the task, or calling [`stop()`](../api/core/scheduler.md#task.stop) on it, requests a stop and waits for
the work to return, so check the token often:

```cpp
--8<-- "docs/snippets/how-to/background.cpp:start-task"
```

The `task` is held in a `shared_ptr` so both buttons can reach it. Assigning a new task to
`*worker` stops the previous one first.

`stop()` waits on the UI thread, so the window doesn't respond until the work notices the stop.
Check the token at short intervals, as the example does every 100,000 numbers.

## Tie work to an element

[`.with_task(work)`](../api/widgets/widget.md#element.with_task) starts the work when the element appears and stops it when the element is
removed. This label checks the free disk space every two seconds while it is shown:

```cpp
--8<-- "docs/snippets/how-to/background.cpp:with-task"
```

[`sleep_for(duration, stop)`](../api/core/scheduler.md#sleep_for) waits like `std::this_thread::sleep_for`, but returns false at once
when a stop is requested, so the loop ends without waiting out the two seconds.

## Run something later or repeatedly

For short work that can stay on the UI thread, use a timer. Timer callbacks run on the UI thread
and can write signals directly.

[`.with_timer(interval, f)`](../api/widgets/widget.md#element.with_timer) calls `f` at an interval while the element is shown:

```cpp
--8<-- "docs/snippets/how-to/background.cpp:with-timer"
```

[`after(delay, f)`](../api/core/timer.md#after) calls `f` once, and [`every(interval, f)`](../api/core/timer.md#every) repeats. Both return a `timer`. The
callback stops when the last copy of the timer is destroyed or released with `stop()`:

```cpp
--8<-- "docs/snippets/how-to/background.cpp:after"
```

## Full program

??? example "docs/snippets/how-to/background.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/background.cpp"
    ```
