# Build options

## CMake options

Pass these when you configure AquariTK, for example `-DAQR_WITH_VULKAN=OFF`. When AquariTK is
built as part of your project, `set()` them before `add_subdirectory()` or
`FetchContent_MakeAvailable()`.

### Rendering and display

| Option | Default | Effect |
| --- | --- | --- |
| `AQR_WITH_VULKAN` | `ON` | Build the Vulkan renderer. Turning it off removes the Vulkan-Headers dependency. |
| `AQR_WITH_SOFTWARE_RENDERER` | `ON` | Build the software renderer. |
| `AQR_WITH_WAYLAND` | `ON` | Build the Wayland display backend (Linux and FreeBSD). |
| `AQR_WITH_X11` | `ON` | Build the X11 display backend (Linux and FreeBSD). |

At least one renderer must be enabled, and on Linux and FreeBSD at least one display backend.

### Images

| Option | Default | Effect |
| --- | --- | --- |
| `AQR_WITH_PNG` | `ON` | Decode PNG images with libpng. |
| `AQR_WITH_JPEG` | `ON` | Decode JPEG images with libjpeg-turbo. |
| `AQR_WITH_WEBP` | `ON` | Decode WebP images with libwebp. |
| `AQR_WITH_GIF` | `ON` | Decode GIF images with giflib. |
| `AQR_WITH_SVG` | `ON` | Draw SVG documents with the bundled nanosvg. |

Turning a format off removes its library dependency. Images in that format then fail to load.

### Optional modules

| Option | Default | Effect |
| --- | --- | --- |
| `AQR_WITH_SERVO` | `OFF` | Build `aqr::web_servo`, a web view with a statically linked Servo engine. Linux, or Windows with MSVC. |

### Localization

| Option | Default | Effect |
| --- | --- | --- |
| `AQR_LOCALES` | empty | Semicolon-separated locale tags whose formatting data to bundle, such as `en-US;de-DE`. `en-US` is always included. Empty bundles all locales, and a short list makes the library smaller. |

### Project

| Option | Default | Effect |
| --- | --- | --- |
| `AQR_BUILD_EXAMPLES` | `ON` | Build the examples, the gallery and the documentation snippets. |
| `AQR_BUILD_TESTS` | `ON` | Build the test suite. Needs Catch2 3. |
| `AQR_INSTALL` | `ON` when AquariTK is the top-level project | Generate install rules and the `AquariTK` CMake package. |
| `AQR_DOCS_REPOSITORY_URL` | empty | Repository URL for the documentation site's edit buttons. |
| `AQR_DOCS_SITE_URL` | empty | URL the documentation site is published at, ending in `/`. The 404 page, the sitemap and canonical links need it when the site is served from a sub-path. |
| `AQR_WARNINGS` | `OFF` | Compile AquariTK's own code, tests and examples with extra warnings: `/W4` with MSVC, `-Wall -Wextra` with GCC and Clang. |
| `AQR_WARNINGS_AS_ERRORS` | `OFF` | Treat warnings in AquariTK's own code, tests and examples as errors. |

## Environment variables

These change behavior at runtime, without rebuilding.

| Variable | Values | Effect |
| --- | --- | --- |
| `AQR_BACKEND` | `auto`, `wayland`, `x11`, `win32` | Require a display backend instead of picking the first that works. See [Rendering and platforms](../explanation/rendering-and-platforms.md). |
| `AQR_LOG` | rules such as `debug` or `aqr.platform=debug,aqr.text=warning` | Set log levels, globally or per category. Levels: `trace`, `debug`, `info`, `warning`, `error`, `off`. |
| `AQR_IM_MODULE` | `auto`, `ibus`, `fcitx`, `xim`, `compose` | On X11, choose the input method for composed text, such as Chinese or Japanese. `auto`, the default, tries the one the session's `XMODIFIERS` names first, then fcitx, IBus and XIM. `compose` uses only the keyboard's compose sequences. An unavailable input method falls back to `compose`. |
| `AQR_INSPECT` | `1` | Open the inspector at startup, in applications that call `aqr::enable_inspector()`. |

## Build targets

| Target | Builds |
| --- | --- |
| `aqr_docs` | The API reference, from the source, with Doxygen. Needs Doxygen 1.11 or newer and Python 3. |
| `aqr_site` | This documentation site, with Zensical. Needs the Zensical version in `docs/requirements.txt`. |
| `doc_tutorial_step1` … `doc_tutorial_step5` | The tutorial's programs. |
