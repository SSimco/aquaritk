# Save settings and data

Each desktop has its own place for settings, application data and caches: `~/.config` on Linux and
the application data folders on Windows, for example. [`aqr::writable_location`](../api/platform/standard_paths.md#writable_location) returns the right
directory, so your program doesn't hard-code paths. The code comes from
[`docs/snippets/how-to/paths.cpp`](#full-program).

## Pick an application ID

Your files go in a directory of their own, named after an application ID in reverse-DNS form:

```cpp
--8<-- "docs/snippets/how-to/paths.cpp:app_id"
```

Use the same ID for the window's [`.app_id(...)`](../api/widgets/window.md#window.app_id), so the desktop matches the window to your application.
The parts hold letters, digits, `_` and `-`, and don't start with a digit. The ID must also be a
valid folder name on Windows, so `con.example`, whose first part is a reserved device name, isn't
allowed.

## Choose a location

[`standard_location`](../api/platform/standard_paths.md#standard_location) names what the files are for:

| Location | For | Linux | Windows |
| --- | --- | --- | --- |
| `config` | settings | `~/.config/<id>` | `%LOCALAPPDATA%\<id>` |
| `data` | documents and files the application keeps | `~/.local/share/<id>` | `%APPDATA%\<id>` |
| `cache` | files you can make again, such as thumbnails | `~/.cache/<id>` | `%LOCALAPPDATA%\<id>\cache` |
| `state` | state to restore after a restart, such as recent files | `~/.local/state/<id>` | `%LOCALAPPDATA%\<id>\State` |
| `runtime` | sockets and other files for one login session | `$XDG_RUNTIME_DIR/<id>` | none |
| `temporary` | temporary files | `/tmp` | `%TEMP%` |
| `home`, `desktop`, `documents`, `downloads`, `music`, `pictures`, `videos` | the user's own folders | | |

On Linux, the `XDG_CONFIG_HOME`, `XDG_DATA_HOME` and related variables change these directories,
and the user's folders follow `~/.config/user-dirs.dirs`. Only the first five locations take the
application ID. The others are shared with every application.

## Save a file

[`writable_location(location, app_id)`](../api/platform/standard_paths.md#writable_location) returns the directory to write to, or nothing when the platform has none,
such as `runtime` on Windows. The directory may not exist yet, so create it first:

```cpp
--8<-- "docs/snippets/how-to/paths.cpp:save"
```

## Read it back

[`locate_file(location, name, app_id)`](../api/platform/standard_paths.md#locate_file) returns the first copy of a file that exists, or nothing:

```cpp
--8<-- "docs/snippets/how-to/paths.cpp:load"
```

For `config` and `data`, the search continues after the writable directory into the system-wide
ones: `/etc/xdg` and the directories in `XDG_DATA_DIRS`, such as `/usr/share`, on Linux, and
`%PROGRAMDATA%` for `data` on Windows. A package can install default settings there, and the
user's own copy takes precedence once it's saved.

## Find every copy

[`locate_files`](../api/platform/standard_paths.md#locate_files) returns every copy in the same order, the user's first. [`executable_directory()`](../api/platform/standard_paths.md#executable_directory) returns
the folder the program runs from, for files installed beside it:

```cpp
--8<-- "docs/snippets/how-to/paths.cpp:search"
```

[`standard_locations(location, app_id)`](../api/platform/standard_paths.md#standard_locations) returns the directories themselves, in search order, including ones
that don't exist. None of these functions create directories or need [`aqr::run`](../api/widgets/app.md#run), so they work at
startup.

## Full program

??? example "docs/snippets/how-to/paths.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/paths.cpp"
    ```
