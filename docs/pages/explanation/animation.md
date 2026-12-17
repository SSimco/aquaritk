# Animation

This page explains how AquariTK animates: what an animated value is, how it moves, and when the
app draws frames. The [animation guide](../how-to/animate-changes.md) shows how to use it.

## An animated value is a signal that moves

An [`aqr::animated<T>`](../api/core/animation.md#animated) holds a current value and a target. Reading it works like reading a signal:
a style, label or layer that reads it is recorded as depending on it. While the value moves toward
its target, it changes once per frame, and each reader updates the way it would for any other
signal change.

So animation needs no separate system for each property. Any setting that accepts a function can
be animated, by reading an animated value in that function. A button's background, a layer's
opacity and a custom widget's paint code all follow the same rule.

[`aqr::animate(source, motion)`](../api/core/animation.md#animate) builds on this. It makes an animated value with an effect that
reads `source` and calls [`animate_to`](../api/core/animation.md#animated.animate_to) with each new result. The value follows its source smoothly
instead of jumping.

## Tweens and springs move differently

A **tween** moves from where the value is to the target over a fixed duration. An easing curve
maps time to progress, so the value can start slowly and speed up, or slow down as it arrives. A
tween always takes its duration, however far the value moves.

A **spring** treats the value as a weight pulled toward the target. It has no fixed duration: it
moves until it settles. `response` sets how quickly it reacts, and `damping_ratio` how much it
overshoots. Below 1 the value passes the target and swings back. At 1 or above it arrives without
overshooting.

The difference shows when a target changes mid-way. Every new target starts a new motion from the
current value. A tween starts its curve again from the current value, ignoring how fast the value was moving, so
a reversal can look abrupt. A spring keeps the speed
the value has, so it curves smoothly toward the new target. This is why springs suit things the
user moves directly, and tweens suit fades and color changes.

## Frames are drawn only while something moves

When nothing animates, an AquariTK app draws nothing and waits for events. When an animated value
starts moving, the window asks the platform for frames, timed to the display's refresh.

On each frame, the event loop advances every running animation to the frame's time, runs the
updates that depend on them, and paints. When the last animation reaches its target, the window
stops asking for frames and the app is idle again. Because each value is computed from the frame's
time, the motion keeps its speed even when frames are dropped.

Animations belong to the UI thread, like signals. Create and read them there.

## Animating content in and out

Showing and hiding content is harder than changing a value: content that is removed at once can't
fade out. [`aqr::when`](../api/widgets/when.md#when) handles this with an [`animated<float>`](../api/core/animation.md#animated) that it passes to the content's
factory. When the condition becomes true, the content is created and the value runs from 0 to 1.
When it becomes false, the value runs back to 0, and the content is removed only once it arrives.
The factory decides what the value controls, such as opacity or height.

Style changes work through the same mechanism: with a [`style_transition`](../api/widgets/widget.md#style_transition), a widget blends its old
and new style over the transition, drawing each frame with the blend. Only fields that change the
drawing blend. A field that changes the size switches at once, so layout doesn't run every frame.
[Styles and themes](styles-and-themes.md) explains which fields those are.

## Reduced motion

When the desktop asks for reduced motion, every running animation jumps to its target on the next
frame and its completion callbacks run. Code that waits for an animation to finish still
continues, and nothing is left half-way. Because this happens in one place, apps get it without
checking the setting themselves.
