# The layout model

Layout decides where each element goes and how big it is. In AquariTK, elements say how much
space they want, and containers share out the space they get. You rarely set positions or sizes
yourself.

## Each element states a range, not a size

Along each axis, an element reports an [`axis_constraints`](../api/layout/flex.md#axis_constraints):

- `min`, the smallest length it can work with;
- `preferred`, the length it would like;
- `max`, the largest length it can use, unlimited by default;
- `stretch`, a weight for taking extra space, 0 by default.

A label prefers the width of its text. A button prefers its content plus padding. Neither
stretches, so in a row they stay at their preferred width when there is room to spare.

## Measure, then arrange

Layout runs in two passes.

**Measure** goes from the leaves up. Each element reports its width constraints first, then its
height constraints for a given width. Height comes second because it often depends on width: a
label that wraps needs more lines when it is narrow. A container measures its children and combines
their answers into its own.

**Arrange** goes from the window down. The window gives its content its own size, and each
container divides the rectangle it receives among its children, who do the same.

Layout runs again when something that affects it changes, such as a label's text.

## How a row or column shares space

A [`row`](../api/widgets/container.md#row) lays its children out along the horizontal axis, its main axis, and a [`column`](../api/widgets/container.md#column) along the
vertical one. Along the main axis, each child starts at its preferred length. Then:

- **When there is space left over**, it goes to children with a `stretch` above 0, in proportion
  to their weights, until each reaches its `max`. A child with `stretch(2)` gets twice the extra
  space of one with `stretch(1)`. If no child stretches, the space stays empty at the end, or
  wherever [`.alignment(...)`](../api/widgets/container.md#column.alignment) puts it: `start`, `end`, `center`, or between the children with
  `space_between`, `space_around` and `space_evenly`.
- **When there is too little space**, children shrink. Stretching children shrink first, by
  weight, then all children shrink evenly, but none below its `min`. If the minimums don't fit,
  the content overflows.

Spacing set with [`.spacing(n)`](../api/widgets/container.md#column.spacing) is kept between neighbours and isn't shared out.

Across the main axis, every child fills the container by default, up to its `max`. That is why a
button in a column is as wide as the column. Use [`.cross_alignment(...)`](../api/widgets/container.md#column.cross_alignment) on the container to
place children at the `start`, `end` or `center` instead, at their preferred size, or on their
text `baseline` in a row.

To set these for one child, wrap it: [`layout_item(child).stretch(1)`](../api/widgets/layout_item.md#layout_item.stretch) gives it the remaining space,
and [`.alignment(...)`](../api/widgets/layout_item.md#layout_item.alignment) overrides the cross alignment for that child only.

A row or column with a child that stretches along its main axis stretches along that axis too,
so a column holding a stretching list grows with its window.

## Other containers

- A [`flow`](../api/widgets/flow.md#flow) places children in a line like a row, and wraps onto a new line when the next child
  doesn't fit at its preferred length. Use it for tags, toolbars and galleries of tiles.
- A [`grid`](../api/widgets/grid.md#grid) lines children up in rows and columns. Each column is as wide as its widest cell, and
  each row as tall as its tallest. [`cell(child).column_stretch(1)`](../api/widgets/grid.md#cell.column_stretch) lets a column take extra width,
  and cells can span several rows or columns.
- A [`stack`](../api/widgets/stack.md#stack) places its children on top of each other in the same area, the first at the back.
  [`at(child)`](../api/widgets/stack.md#at) positions a child within it.

## Setting sizes yourself

Every widget takes modifiers that override what it measures:

| Modifier | Effect |
| --- | --- |
| [`.width(w)`](../api/widgets/widget.md#widget.width), [`.height(h)`](../api/widgets/widget.md#widget.height), [`.size(s)`](../api/widgets/widget.md#widget.size) | fixed length: min, preferred and max all set |
| [`.min_width(w)`](../api/widgets/widget.md#widget.min_width), [`.max_width(w)`](../api/widgets/widget.md#widget.max_width) and the height versions | one limit only |
| [`.preferred_width(w)`](../api/widgets/widget.md#widget.preferred_width), [`.preferred_height(h)`](../api/widgets/widget.md#widget.preferred_height) | the starting length, inside the limits |
| [`.padding(insets)`](../api/widgets/widget.md#widget.padding) | space inside the widget, around its content |
| [`.margin(insets)`](../api/widgets/widget.md#widget.margin) | space outside the widget, between it and its neighbours |

Prefer limits to fixed sizes. A fixed width that suits English text can cut off a translation, or
text at a larger font size.

## Scrolling areas

A [`scroll_view`](../api/widgets/scroll_view.md#scroll_view) or a [`list`](../api/widgets/list.md#list) can show any amount of content, so it doesn't ask for the size of its
content. It prefers a modest default size, set by the theme, and has a `stretch` of 1, so it takes
the space left over in its container.

## Right-to-left languages

Insets use `start` and `end` instead of left and right. In a right-to-left language such as
Arabic or Hebrew, rows run from right to left and `start` is on the right, so a layout written
once works in both directions.
