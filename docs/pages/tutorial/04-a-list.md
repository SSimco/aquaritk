# 4. A list

A task list needs a collection that the interface can follow item by item. That collection is a
[`list_model`](../api/widgets/list_model.md#list_model).

## The task type

Above `main`, define what a task is:

```cpp
--8<-- "docs/snippets/tutorial/step4.cpp:model"
```

The defaulted `operator==` lets AquariTK skip an update when a value is set to what it already
was.

## One row per task

Each task gets a checkbox and a Remove button. Put the row in its own function:

```cpp
--8<-- "docs/snippets/tutorial/step4.cpp:row"
```

- Each item in a `list_model` is its own [`signal<task>`](../api/core/signal.md#signal). The row receives that signal, so the
  row updates when its own task changes and is left alone when another one does.
- [`aqr::binding<bool>`](../api/core/signal.md#binding) connects the checkbox to one field of the task. The first lambda reads the
  value, and the second writes it back with [`item.update(...)`](../api/core/signal.md#signal.update), which edits the task in place.
- To remove the task, the row looks for its own signal in the model with [`same_source`](../api/core/signal.md#signal.same_source), which
  compares identity rather than value. Two tasks can have the same title, but never the same
  signal.

## The list

In `main`, replace the `last` signal with a model, and show it:

```cpp
--8<-- "docs/snippets/tutorial/step4.cpp:list"
```

- [`aqr::list(tasks, factory)`](../api/widgets/list.md#list) is a scrolling list. It calls the factory for each item as the item
  scrolls into view, and keeps each row for as long as its task is in the model, even when other
  tasks are added, removed or moved. Lists of hundreds of thousands of items stay fast.
- A list takes all the height the other children don't need, without any setting.
- `tasks()` reads every item, so the "left" label follows both the list and each checkbox.

Add a few tasks, tick some off, and remove one. The count at the bottom follows along.

[Next: Polish](05-polish.md){ .md-button }
