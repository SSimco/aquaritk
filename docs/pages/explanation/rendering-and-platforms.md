# Rendering and platforms

An AquariTK window needs two things from the system: a *display backend*, which provides the
window, input and desktop services, and a *renderer*, which draws the window's contents. Both are
chosen when the application starts.

## Display backends

| Platform | Backends |
| --- | --- |
| Linux and FreeBSD | Wayland, then X11 |
| Windows | Win32 |

On Linux and FreeBSD, AquariTK tries the backends in order and uses the first that connects.
Under a Wayland session it uses Wayland, and when there's no Wayland compositor it falls back to
X11. Set `AQR_BACKEND=wayland` or `AQR_BACKEND=x11` to require one. The application then fails to
start if that backend is unavailable, instead of falling back.

Each backend is optional at build time (`AQR_WITH_WAYLAND`, `AQR_WITH_X11`), so a build for one
kind of system can leave out the other's dependencies. At least one must be enabled.

The backend also connects the platform services that aren't windows: accessibility (AT-SPI on
Linux, UI Automation on Windows), the tray, notifications, input methods, desktop settings such as
the dark mode preference, and file dialogs (through the XDG desktop portal on Linux).

## Renderers

AquariTK has two renderers, and your interface code works the same with either:

- The **Vulkan renderer** draws on the GPU. It's the default when the build includes it and a Vulkan
  device is available.
- The **software renderer** draws on the CPU, using several threads. It needs no GPU or driver, which makes it the
  fallback, and also suits virtual machines, remote sessions and tests.

With the default options, AquariTK tries Vulkan first and uses the software renderer if that
fails. To choose, pass [`graphics_options`](../api/gfx/device.md#graphics_options) to [`run`](../api/widgets/app.md#run):

```cpp
return aqr::run(shown, {.backend = aqr::graphics_backend::software});
```

`graphics_backend::vulkan` requires Vulkan and fails if it's unavailable, instead of falling back.
For the software renderer, [`software_threads`](../api/gfx/device.md#graphics_options.software_threads) sets the thread count, including the UI thread. The
default, zero, uses up to four.

Each renderer is optional at build time (`AQR_WITH_VULKAN`, `AQR_WITH_SOFTWARE_RENDERER`), and at
least one must be enabled. A software-only build doesn't need Vulkan-Headers.

## Diagnosing the choice

`AQR_LOG` sets log levels as a comma-separated list of `category=level` rules, where the level
is one of `trace`, `debug`, `info`, `warning`, `error` or `off`, and a rule without a category
applies to all of them. With `AQR_LOG=aqr.platform=debug`, AquariTK logs which display backend it
connected to and why the others failed.
