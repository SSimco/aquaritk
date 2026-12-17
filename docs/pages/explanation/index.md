# Explanation

These pages describe how AquariTK works and why it's built this way. They don't walk you through
a task, so read them when you want to understand the library rather than get something done.

- [The reactive model](reactive-model.md): elements, signals and effects, and how a change on one
  side reaches the screen.
- [The layout model](layout-model.md): how elements ask for space and containers share it out.
- [Input and focus](input-and-focus.md): where pointer, keyboard and text input go, and the order
  in which a key press reaches widgets and shortcuts.
- [Styles and themes](styles-and-themes.md): where a widget's appearance comes from, and what a
  style change costs.
- [Animation](animation.md): animated values as signals, tweens and springs, and when frames are
  drawn.
- [Threads](threads.md): what the UI thread owns, how background work hands back results, and
  which callbacks run where.
- [Accessibility](accessibility.md): how AquariTK presents your interface to screen readers, and
  what you add.
- [Module structure](module-structure.md): the layers of the library, and what `import aqr;` gives
  you.
- [Rendering and platforms](rendering-and-platforms.md): how AquariTK picks a renderer and a
  window system, and how to override the choice.
