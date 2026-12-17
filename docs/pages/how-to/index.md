# How-to guides

Each guide answers one practical question and assumes you already know the basics from the
[tutorial](../tutorial/index.md).

## Setting up

- [Use AquariTK in a CMake project](use-in-cmake-project.md): with `find_package`, `FetchContent` or
  `add_subdirectory`.
- [Translate your application](translate-your-app.md): mark text, compile gettext catalogs, and
  switch languages at runtime.
- [Customize the theme](customize-the-theme.md): change colors and metrics for a window or one part
  of it.
- [Format numbers and dates](format-numbers-and-dates.md): numbers, amounts, dates and times in the
  user's regional conventions.
- [Save settings and data](save-settings-and-data.md): find the right folders for settings, data
  and caches on each platform.

## App structure

- [Add menus and shortcuts](add-menus-and-shortcuts.md): a menu bar, context menus, and keyboard
  shortcuts for a window or the whole application.
- [Open windows and dialogs](open-windows-and-dialogs.md): more windows, modal dialogs,
  confirmation before closing, and the system's file dialogs.
- [Build a form](build-a-form.md): labelled fields, validation and error messages.
- [Show tooltips and popups](show-tooltips-and-popups.md): hints on hover, and panels that open
  next to a widget.
- [Divide a window into panes](divide-a-window-into-panes.md): splitters the user drags and
  collapses, group boxes and separators.
- [Control window size and sessions](control-window-size-and-sessions.md): size limits, full
  screen on a chosen monitor, and reopening windows where they were.

## Data and navigation

- [Show large lists](show-large-lists.md): keep hundreds of thousands of items responsive, and
  update, move and scroll to them.
- [Show tables and grids](show-tables-and-grids.md): columns, sorting, selection, and tiles that
  wrap to the width.
- [Organize pages with tabs and docks](organize-pages-with-tabs-and-docks.md): tabs made on first
  use, tabs the user closes, and panels the user arranges and you save.
- [Navigate between pages](navigate-between-pages.md): a history of typed pages with Back and
  transitions.

## Content

- [Show images and icons](show-images-and-icons.md): pictures, SVG, background loading, and icons
  that follow the theme.
- [Style and edit text](style-and-edit-text.md): styled spans, links, markup, and plain and rich
  text editors.
- [Animate changes](animate-changes.md): animated values, tweens and springs, content that fades
  in and out, and style transitions.
- [Handle touch and gestures](handle-touch-and-gestures.md): hover, double-click, pan, pinch and
  raw touch contacts.
- [Show frames from a decoder](show-frames-from-a-decoder.md): video or camera frames that replace
  each other in one texture.

## Background work

- [Run background work](run-background-work.md): run slow work on another thread, send its
  results to the UI, and use timers.

## Custom widgets

- [Draw custom graphics](draw-custom-graphics.md): paint shapes, paths and gradients that follow
  your data.
- [Write a custom widget](write-a-custom-widget.md): a widget of your own with a style, keyboard
  input and screen reader support.

## Desktop integration

- [Add a tray icon and notifications](add-a-tray-icon-and-notifications.md): an icon with a menu in
  the system tray, desktop notifications, and opening files and links.
- [Use the clipboard](use-the-clipboard.md): copy and paste text, images and other formats.
- [Create layer shell surfaces](create-layer-shell-surfaces.md): panels, docks and overlays
  outside the normal stack of windows.
- [Embed native rendering](embed-native-rendering.md): draw into part of a window with Vulkan or
  another graphics API.
- [Support drag and drop](support-drag-and-drop.md): take dropped files and data, and start drags
  other apps can take.
- [Customize the title bar](customize-the-title-bar.md): put your own controls in the title bar,
  and follow fullscreen and the actions the desktop offers.
- [Adapt to the window size](adapt-to-the-window-size.md): switch arrangements at breakpoints.
- [Follow desktop settings](follow-desktop-settings.md): dark mode, high contrast, text scale and
  accent color, in your code and your own theme.
- [Show web content](show-web-content.md): a web page in a window, with the Servo engine.

## Debugging and testing

- [Inspect a running app](inspect-a-running-app.md): browse the element tree and properties, and
  read and write logs.
- [Test your UI](test-your-ui.md): check state, views and actions without opening a window.
