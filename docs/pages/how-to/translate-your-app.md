# Translate your application

AquariTK uses gettext catalogs (`.po` files), compiled into your program at build time. The built-in
controls already ship with their own translations. This guide covers your application's text. The
[full programs](#full-programs) are at the end of this page.

## 1. Mark the text

Wrap user-visible text in one of these functions instead of passing a plain string:

| Function | Use it for |
| --- | --- |
| `aqr::tr("Text", args...)` | most messages |
| `aqr::trc("context", "Text", args...)` | the same English words with different meanings, such as "Standard" as a shipping speed |
| `aqr::trn("{0} item", "{0} items", count, args...)` | messages that depend on a number |

Each returns a text binding, so it can go anywhere a widget accepts text. It updates when the
language changes, and arguments can be signals or lambdas, like any other reactive text:

```cpp
--8<-- "docs/snippets/how-to/translate.cpp:messages"
```

The placeholders use `std::format` syntax with explicit indexes (`{0}`, `{1}`), so translators can
reorder them. In `trn`, the count is always `{0}`. It decides which plural form is used and can
also appear in the text.

`examples/localization.cpp` is a fuller program. It also formats dates and currencies, and
switches language from a menu.

## 2. Extract the messages

Use `xgettext` with AquariTK's function names as keywords to create a template:

```sh
xgettext --language=C++ --from-code=UTF-8 \
  --keyword=tr --keyword=trc:1c,2 --keyword=trn:1,2 \
  --output=localization/app.pot src/*.cpp
```

Then create one catalog per language with `msginit`, or update existing catalogs with
`msgmerge --update de.po app.pot`.

## 3. Compile the catalogs into your program

In the `CMakeLists.txt` that defines your target, call `aqr_add_translations(target factory files...)`:

```cmake
--8<-- "examples/CMakeLists.txt:translations"
```

This compiles the `.po` files into a source file and adds it to the target. The source file
defines a function named after the second argument. Declare it in your code:

```cpp
--8<-- "examples/localization.cpp:declare"
```

and install its catalog at startup:

```cpp
--8<-- "examples/localization.cpp:install"
```

## 4. Choose the language

By default, the interface follows the system's preferred language and falls back to English.
To let the user choose instead:

- `aqr::set_language("de-DE")` switches the interface to that language. All translated text and the
  built-in controls update immediately.
- `aqr::use_system_language()` returns to following the system.
- `aqr::language()` returns the current language tag. Labels and effects that call it update when
  the language changes.

The language only affects text. Dates, numbers and currencies follow a *locale*. To change both
together, also call [`aqr::set_locale(tag)`](../api/core/locale.md#set_locale) with the same tag, as
`examples/localization.cpp` does. [Format numbers and dates](format-numbers-and-dates.md) shows how
to format your own text with the same locale.

## Full programs

??? example "docs/snippets/how-to/translate.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/translate.cpp"
    ```

??? example "examples/localization.cpp"

    ```cpp
    --8<-- "examples/localization.cpp"
    ```
