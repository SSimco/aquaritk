# Module structure

AquariTK is written entirely as C++ modules. There are no public headers. Applications write
`import aqr;` and link `aqr::aqr`.

## Layers

`aqr` is an umbrella module that re-exports one module per layer. Each layer is a separate
library, `aqr::<layer>`, built from one module, `aqr.<layer>`, whose partitions group related
types. Each layer may use only the layers below it:

| Layer | Depends on | Contains |
| --- | --- | --- |
| `aqr.core` | | signals and effects, geometry, colors, timers, background tasks, logging, locales |
| `aqr.i18n` | core | message translation: `tr`, `trn`, catalogs, the UI language |
| `aqr.a11y` | core | the accessibility tree that screen readers see |
| `aqr.text` | core | fonts, shaping, bidirectional text, paragraph layout |
| `aqr.image` | core | decoding PNG, JPEG, WebP, GIF and SVG |
| `aqr.platform` | core, a11y | windows, input, the desktop, tray, notifications, dialogs; one backend per window system |
| `aqr.gfx` | core, text, image, platform | the canvas and the Vulkan and software renderers |
| `aqr.layout` | core, text | the layout algorithms: box, flex, grid |
| `aqr.gui` | core, i18n, platform, image, gfx | the application object, clipboard, shortcuts, preferences, file dialogs |
| `aqr.widgets` | all of the above | elements, windows, layout containers, lists, themes, `when`, `dynamic`, `each` |
| `aqr.controls` | widgets | buttons, text inputs, checkboxes, sliders, menus, tables and other controls |

The API reference has one section per layer and one page per partition, so a type's page also
tells you where it lives.

## What `import aqr;` gives you

Everything in the table above. You can also import a single layer, such as `import aqr.core;`.

Two modules are separate, because most applications don't need them:

- `aqr.inspect` (`aqr::inspect`) is a debugging window that shows the element tree and the
  properties of the selected element. Call `aqr::enable_inspector()` before [`aqr::run`](../api/widgets/app.md#run), then open it
  with Ctrl+Shift+I, or set `AQR_INSPECT=1` to open it at startup.
- `aqr.web.servo` (`aqr::web_servo`) is a web view backed by the Servo engine. It exists only when
  AquariTK is built with `AQR_WITH_SERVO=ON`.

## The public API boundary

Names in `aqr::detail` are implementation details, even when a module exports them so another
layer can use them. They aren't covered by the API reference and can change at any time.
