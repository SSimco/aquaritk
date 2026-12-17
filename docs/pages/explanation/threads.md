# Threads

This page explains which thread an AquariTK app's objects belong to, how work on other threads
hands results back, and which callbacks you can expect on which thread. The
[background work guide](../how-to/run-background-work.md) shows the code.

## One thread owns the UI

The thread that builds the windows and calls [`aqr::run`](../api/widgets/app.md#run) is the UI thread, usually `main`. It owns
the signals, effects, animations and elements it creates. Event handling, layout, painting and
every effect run there, one after another.

Because one thread does all of this, none of it needs locks. A click handler can read a signal,
write another, and know that no effect runs in between and no frame is painted with half the
change. The [reactive model](reactive-model.md) relies on this: updates are collected while a
handler runs and applied together afterwards.

The cost is that slow work on the UI thread freezes the window. Reading a large file, waiting on
the network or a long calculation belongs on another thread.

## Other threads don't touch UI objects

A signal checks its thread when it's written or destroyed, and stops the program with a message
if that's the wrong thread. Reading a signal or calling an element from another thread isn't
checked, but it isn't safe either: the UI thread may be changing the same object at that moment.

Background work therefore takes copies of the data it needs before it starts, and gives its results
back by asking the UI thread to apply them.

## Results go back through a queue

Each UI thread has a queue of functions to run. [`aqr::ui_scheduler()`](../api/core/scheduler.md#ui_scheduler) returns a handle to it, which
any thread can use. [`post(function)`](../api/core/scheduler.md#ui_scheduler_handle.post) adds a function, and wakes the UI thread if it's waiting for
events. The UI thread runs posted functions between events, in the order they were posted.

[`ui_writer`](../api/core/scheduler.md#ui_writer) is the common case of this: a handle to one signal that background code can [`set`](../api/core/scheduler.md#ui_writer.set) or
[`update`](../api/core/scheduler.md#ui_writer.update), each call posting the change. It's made on the UI thread, because it holds a copy of the
signal, and when its last copy is released on another thread, that copy is sent back to the UI
thread to be destroyed.

Once the app has quit, the queue closes. `post`, `set` and `update` then return `false`, and the
background work can stop.

## Background work has an owner

[`start_task(work)`](../api/core/scheduler.md#start_task) runs work on a new thread and returns a [`task`](../api/core/scheduler.md#task) that owns it. Destroying the task
asks the work to stop, through a `std::stop_token`, and waits for it to finish. So background work
never outlives the object that started it, and never writes to a window that has closed.

The waiting happens on the UI thread. Work that checks its stop token rarely keeps the window
frozen while it finishes, which is why [`aqr::sleep_for(duration, stop)`](../api/core/scheduler.md#sleep_for) returns as soon as a stop
is requested instead of sleeping out the full time.

## Which callbacks run where

AquariTK calls application code on the UI thread, so it can write signals directly:

- event handlers, effects, style functions and element factories;
- timers from [`after`](../api/core/timer.md#after), [`every`](../api/core/timer.md#every) and [`with_timer`](../api/widgets/widget.md#element.with_timer);
- results from the desktop: file and color dialogs, clipboard reads, dropped data, notification
  actions, and web view script results;
- images loaded with [`load_image_async`](../api/image/loading.md#load_image_async) and its relatives, which are decoded on another thread
  and delivered on the UI thread;
- [`native_view`](../api/widgets/native_view.md#native_view) surface callbacks. A renderer on its own thread must synchronize with them.

Two exceptions run on whatever thread is involved:

- the work passed to `start_task` and [`.with_task`](../api/widgets/widget.md#element.with_task), on its own thread;
- a log sink set with [`set_log_sink`](../api/core/log.md#set_log_sink), which receives messages from whichever thread logs them,
  one at a time.
