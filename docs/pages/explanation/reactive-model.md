# The reactive model

AquariTK is a *retained-mode* toolkit: you build a tree of elements once, and it stays alive and
updates itself. You never redraw or reconfigure a widget by hand. Instead, the tree reads
*signals*, and when a signal changes, only the parts that read it update.

## Elements are handles

An element, such as a [`label`](../api/widgets/label.md#label), a [`column`](../api/widgets/container.md#column) or a [`window`](../api/widgets/window.md#window), is a small handle to a node in the tree.
Copying it doesn't copy the node: both copies refer to the same widget. That's why builder calls
like [`.spacing(8)`](../api/widgets/container.md#column.spacing) can return a new value cheaply, and why a lambda can capture `entries` and later
call [`entries.scroll_to_index(0)`](../api/widgets/list.md#list.scroll_to_index) on the live list.

## Signals hold state

A [`signal<T>`](../api/core/signal.md#signal) is a shared handle to a value. Like elements, copies share the value, so you capture
signals in lambdas by value:

- `s()` reads the value.
- [`s.set(v)`](../api/core/signal.md#signal.set) replaces it, and [`s.update(fn)`](../api/core/signal.md#signal.update) edits it in place.
- Setting a value equal to the current one does nothing, as long as `T` has `operator==`.

There are two kinds of derived value:

- [`computed(fn)`](../api/core/signal.md#computed) caches a value calculated from other signals, and recalculates it when they
  change. Use it when several places need the same derived value, or when the calculation is
  expensive.
- [`binding<T>(get, set)`](../api/core/signal.md#binding) is a two-way view of a value, for controls that both read and write. It
  can convert or validate on the way. The gallery's temperature converter binds a Celsius signal to
  Fahrenheit and Kelvin fields this way:

```cpp
--8<-- "examples/gallery/state.cpp:temperature"
```

## Tracking

Anywhere AquariTK accepts a value, such as text, a color, a style or a theme, it also accepts a
lambda. AquariTK runs the lambda inside an *effect*, which records every signal the lambda reads.
When one of those signals changes, the effect is queued to run again.

Dependencies are recorded on every run, so they follow the code path actually taken. If a lambda
reads `a()` only when `b()` is true, it depends on `a` only while `b` is true.

Reads that happen outside an effect, such as in a click handler, don't subscribe anything. Inside
an effect, wrap a read in [`untracked(...)`](../api/core/signal.md#untracked) when you want the current value without depending on it.

## Batching

Writing a signal doesn't update anything right away: the effects that depend on it are queued.
The event loop runs [`flush_updates()`](../api/core/signal.md#flush_updates) after each batch of events, so a click handler that writes
five signals triggers one update, not five. If an effect writes a signal that another effect reads,
that effect runs in the same flush.

Signals belong to the UI thread that created them. To change one from background work, get a
writer on the UI thread with [`ui_scheduler().writer(signal)`](../api/core/scheduler.md#ui_scheduler), and call [`set`](../api/core/scheduler.md#ui_writer.set) on the writer from the
worker. The write is posted to the UI thread. [`start_task`](../api/core/scheduler.md#start_task) runs background work with a stop token
that's triggered when the task handle is destroyed.

## Changing the structure

A lambda can change a label's text, but not which elements exist. For that, there are three
structural elements, each suited to a different kind of change:

| Element | Use it when | What it keeps |
| --- | --- | --- |
| [`when(condition, factory)`](../api/widgets/when.md#when) | content appears and disappears, optionally animated | nothing: the content is rebuilt each time it appears |
| [`dynamic(source, factory)`](../api/widgets/dynamic.md#dynamic) | content is replaced, such as when switching between views | nothing: rebuilt when the key changes |
| [`each(model, factory)`](../api/widgets/each.md#each) and [`list(model, factory)`](../api/widgets/list.md#list) | there's one child per item in a collection | each item's row, for as long as the item exists |

Rebuilding discards state held inside the old content, such as a half-typed text field or a scroll
position. If that state matters, keep it in a signal outside the factory, or build the content
once and switch between the built elements, as the gallery's page switcher does.

`each` and `list` use the [`list_model`](../api/widgets/list_model.md#list_model)'s stable keys to match rows to items. Moving or editing an
item keeps its row, along with any state in the row.

They differ in where the rows go:

- `list` is a scroll area of its own. It creates rows only for the items in view, and discards
  them as they scroll away. A row's state lasts while it's on screen, so keep anything that must
  survive scrolling in the item. Use `list` for long or unbounded collections.
- `each` creates a child for every item and places them in its parent's layout, so the items can
  sit in a `row`, a `flow` or a form next to other elements and scroll with the rest of the page.
  Use `each` for short collections, such as tags, attachments or a few settings rows.
