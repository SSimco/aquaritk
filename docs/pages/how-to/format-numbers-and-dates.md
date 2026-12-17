# Format numbers and dates

Separators, currency symbols and date order differ by region: 1,234.5 in the United States is
1.234,5 in Germany. An [`aqr::locale`](../api/core/locale.md#locale) holds these conventions, and the formatting functions apply them.
The code comes from [`docs/snippets/how-to/formatting.cpp`](#full-program).

## Choose a locale

The application has one locale. It starts from the user's regional settings, and every window and
built-in control formats with it. [`aqr::set_locale(tag)`](../api/core/locale.md#set_locale) selects a region by its tag, such as `de-DE`,
among the locales bundled with AquariTK, and [`aqr::use_system_locale()`](../api/core/locale.md#use_system_locale) returns to the user's
settings. Here an effect follows a region select:

```cpp
--8<-- "docs/snippets/how-to/formatting.cpp:locale"
```

The argument to `use_system_locale` is a fallback tag, used when the system's settings can't be
read. Without one, the fallback is [`aqr::default_locale()`](../api/core/locale.md#default_locale), the library's own conventions, which
match `en-US` for numbers. When a tag isn't bundled, `set_locale` tries the tag's parents, and then
falls back to `default_locale()`. `set_locale` also takes an [`aqr::locale`](../api/core/locale.md#locale) you build yourself.

[`aqr::current_locale()`](../api/core/locale.md#current_locale) returns the application's locale. A label, effect or computed value that
calls it updates when the locale changes, as the labels below do. To format with another region
without changing the application's locale, pass [`aqr::locale_for(tag)`](../api/core/locale.md#locale_for) or [`aqr::system_locale()`](../api/core/locale.md#system_locale) to the
functions below.

## Format numbers and amounts

[`format_number(value, locale)`](../api/core/locale.md#format_number) applies the locale's decimal and group separators. For a floating-point
value, a third argument fixes the number of fraction digits. [`format_currency(amount, code, locale)`](../api/core/locale.md#format_currency)
takes a three-letter currency code:

```cpp
--8<-- "docs/snippets/how-to/formatting.cpp:numbers"
```

## Format dates and times

[`format_date(date, locale)`](../api/core/locale.md#format_date) writes a `std::chrono::year_month_day` in the locale's numeric pattern, and
[`date_style::long_date`](../api/core/locale.md#date_style) spells out the month. [`format_time(minutes, locale)`](../api/core/locale.md#format_time) takes the minutes since midnight and
uses the locale's 12-hour or 24-hour clock:

```cpp
--8<-- "docs/snippets/how-to/formatting.cpp:dates"
```

[`aqr::to_local(time_point)`](../api/core/locale.md#to_local) converts a clock time to the time in the system's time zone, which `now`
uses to show the current time.

The functions above give these results:

| Tag | Number | Amount | Short date | Long date | Time |
| --- | --- | --- | --- | --- | --- |
| `en-US` | 1,234,567.89 | €19.99 | 12/17/2026 | December 17, 2026 | 2:30 PM |
| `de-DE` | 1.234.567,89 | 19,99 € | 17.12.2026 | 17. Dezember 2026 | 14:30 |
| `fr-FR` | 1 234 567,89 | 19,99 € | 17/12/2026 | 17 décembre 2026 | 14:30 |
| `ja-JP` | 1,234,567.89 | €19.99 | 2026/12/17 | 2026年12月17日 | 14:30 |

## Controls follow the same locale

The built-in controls, such as the date picker and the number input, format with the
application's locale, so they change together with the labels above. A locale also sets the layout
direction: a right-to-left locale, such as Arabic, mirrors every window.

The locale is separate from the language that translated text uses. See
[Translate your app](translate-your-app.md) to change both.

## Full program

??? example "docs/snippets/how-to/formatting.cpp"

    ```cpp
    --8<-- "docs/snippets/how-to/formatting.cpp"
    ```
