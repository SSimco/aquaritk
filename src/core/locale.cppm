export module aqr.core:locale;

import std;
import :error;
import :geometry;
import :signal;

namespace aqr {

/** Clock notation used by time controls. */
export enum class hour_cycle {
    h24,
    h12,
};

/** Sizes of the rightmost, repeated, and minimum leading groups of a number. */
export struct digit_grouping {
    std::size_t primary = 3;
    std::size_t secondary = 3;
    std::size_t minimum = 1;

    bool operator==(const digit_grouping&) const = default;
};

/**
    The conventions of a language and region, including layout direction and the display of numbers, dates, and times.
*/
export struct locale {
    /** Right to left mirrors the window's layout, for languages such as Arabic and Hebrew. */
    layout_direction direction = layout_direction::left_to_right;
    std::chrono::weekday first_weekday = std::chrono::Monday;
    aqr::hour_cycle hour_cycle = aqr::hour_cycle::h24;
    std::string decimal_separator = ".";
    std::string group_separator = ",";
    /** Month names in calendar order, starting with January. */
    std::array<std::string, 12> month_names = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    /** Weekday names in `std::chrono::weekday::c_encoding()` order, starting with Sunday. */
    std::array<std::string, 7> weekday_names = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    std::string am = "AM";
    std::string pm = "PM";
    /** The default pattern used by date pickers. */
    std::string date_format = "%F";
    /** Regional language tag exposed to assistive technology. An empty tag follows the UI language. */
    std::string language{};
    std::array<std::string, 12> abbreviated_month_names = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::string long_date_format = "%e %B %Y";
    /** Grammatical forms for dates. Empty entries use the corresponding calendar month name. */
    std::array<std::string, 12> date_month_names{};
    std::array<std::string, 10> digits = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    digit_grouping grouping{};
    std::string negative_prefix = "-";
    std::string time_separator = ":";
    std::string day_period_separator = " ";
    bool day_period_first = false;
    std::optional<bool> pad_hour{};
    /** Overrides the digit symbols for dates and times when they differ from those for numbers. */
    std::optional<std::array<std::string, 10>> date_time_digits{};
    /** Overrides the regional conventions for currency when those for numbers or language differ. */
    std::optional<std::string> monetary_locale{};

    bool operator==(const locale&) const = default;
};

/** Returns the library's fallback conventions. */
export const locale& default_locale();

/** Looks up a regional tag, then its parent tags, in the bundled locales. A missing language uses `default_locale()`. */
export const locale& locale_for(std::string_view tag);

/**
    Reads the user's regional settings and looks up their bundled conventions.
    An unavailable setting uses the fallback tag, or `default_locale()` if it is empty or unknown.
*/
export locale system_locale(std::string_view fallback = {});

/** Selects the numeric date pattern or the longer one that spells out the month. */
export enum class date_style {
    short_date,
    long_date,
};

/** Formats a valid date with the locale's date pattern. */
export std::string format_date(std::chrono::year_month_day value, const locale& conventions, date_style style = date_style::short_date);

/** Formats minutes since midnight in the locale's clock notation. */
export std::string format_time(std::chrono::minutes value, const locale& conventions);

/**
    Converts a time point to wall-clock time in the system's time zone, truncated to seconds. Falls
    back to UTC when the system can't convert it.
*/
export std::chrono::local_seconds to_local(std::chrono::system_clock::time_point time);

/** Formats an amount in the given three-letter currency using the locale's regional conventions. */
export std::string format_currency(long double amount, std::string_view currency, const locale& conventions);

namespace detail {

export std::vector<std::string> system_ui_languages();

export template <class Value>
concept plain_number = (std::integral<Value> && !std::same_as<Value, bool>) || std::floating_point<Value>;

export template <plain_number Value>
std::string format_number(Value value, std::optional<int> decimals, std::string_view separator, std::string_view group = {}, digit_grouping grouping = {}) {
    if constexpr (std::floating_point<Value>) {
        if (value == 0) {
            value = 0;
        }
    }

    std::string text(32, '\0');

    while (true) {
        std::to_chars_result written;

        if constexpr (std::floating_point<Value>) {
            written = decimals ? std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed, *decimals)
                               : std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed);
        } else {
            written = std::to_chars(text.data(), text.data() + text.size(), value);
        }

        if (written.ec == std::errc{}) {
            text.resize(static_cast<std::size_t>(written.ptr - text.data()));
            break;
        }

        text.resize(text.size() * 2);
    }

    const std::size_t point = std::min(text.find('.'), text.size());

    if (point < text.size()) {
        text.replace(point, 1, separator);
    }

    const std::size_t start = text.starts_with('-') ? 1 : 0;

    if (!group.empty() && grouping.primary && grouping.secondary && point - start > grouping.primary && point - start - grouping.primary >= grouping.minimum) {
        for (std::size_t at = point - grouping.primary; at > start;) {
            text.insert(at, group);

            if (at - start <= grouping.secondary) {
                break;
            }

            at -= grouping.secondary;
        }
    }

    return text;
}

export const std::array<std::string, 10>& calendar_digits(const locale& conventions) {
    return conventions.date_time_digits ? *conventions.date_time_digits : conventions.digits;
}

export std::string localize_digits(std::string_view text, const std::array<std::string, 10>& digits) {
    if (digits == default_locale().digits) {
        return std::string(text);
    }

    std::string result;

    for (const char c : text) {
        if (c >= '0' && c <= '9') {
            result += digits.at(static_cast<std::size_t>(c - '0'));
        } else {
            result += c;
        }
    }

    return result;
}

export std::string ascii_digits(std::string_view text, const std::array<std::string, 10>& digits) {
    if (digits == default_locale().digits) {
        return std::string(text);
    }

    std::string result;

    while (!text.empty()) {
        const auto found = std::ranges::find_if(digits, [&](const std::string& digit) { return !digit.empty() && text.starts_with(digit); });

        if (found == digits.end()) {
            result += text.front();
            text.remove_prefix(1);
        } else {
            result += static_cast<char>('0' + (found - digits.begin()));
            text.remove_prefix(found->size());
        }
    }

    return result;
}

export std::string normalize_number_text(std::string_view text, const locale& conventions) {
    if (!conventions.negative_prefix.empty() && text.starts_with(conventions.negative_prefix)) {
        return "-" + ascii_digits(text.substr(conventions.negative_prefix.size()), conventions.digits);
    }

    constexpr std::string_view minus = "\u2212";

    if (text.starts_with(minus)) {
        return "-" + ascii_digits(text.substr(minus.size()), conventions.digits);
    }

    return ascii_digits(text, conventions.digits);
}

export template <plain_number Value>
std::string format_local_number(Value value, std::optional<int> decimals, std::string_view separator, std::string_view group, const locale& conventions) {
    const auto plain = format_number(value, decimals, separator, group, conventions.grouping);

    if (plain.starts_with('-')) {
        return conventions.negative_prefix + localize_digits(std::string_view(plain).substr(1), conventions.digits);
    }

    return localize_digits(plain, conventions.digits);
}

export bool valid_date_pattern(std::string_view pattern) {
    for (auto percent = pattern.find('%'); percent != std::string_view::npos; percent = pattern.find('%', percent + 2)) {
        if (percent + 1 == pattern.size() || !std::string_view("FYmodebB%").contains(pattern[percent + 1])) {
            return false;
        }
    }

    return true;
}

std::string expand_pattern(std::string_view pattern, auto render) {
    std::string text;

    for (auto percent = pattern.find('%'); percent != std::string_view::npos; percent = pattern.find('%')) {
        text += pattern.substr(0, percent);
        render(text, pattern[percent + 1]);
        pattern.remove_prefix(percent + 2);
    }

    text += pattern;
    return text;
}

const std::string& full_date_month(const locale& conventions, std::size_t month) {
    const auto& name = conventions.date_month_names.at(month);
    return name.empty() ? conventions.month_names.at(month) : name;
}

export std::string format_date_pattern(std::chrono::year_month_day value, std::string_view pattern, const locale& conventions) {
    require(value.ok(), "The date to format must be valid.");
    require(valid_date_pattern(pattern), "A date pattern may use %F, %Y, %m, %o, %d, %e, %b, %B and %%.");
    return expand_pattern(pattern.empty() ? "%F" : pattern, [&](std::string& text, char token) {
        std::string number;

        switch (token) {
        case 'F':
            number = std::format("{:%F}", value);
            break;
        case 'Y':
            number = std::format("{:%Y}", value);
            break;
        case 'm':
            number = std::format("{:%m}", value);
            break;
        case 'o':
            number = std::to_string(static_cast<unsigned>(value.month()));
            break;
        case 'd':
            number = std::format("{:%d}", value);
            break;
        case 'e':
            number = std::to_string(static_cast<unsigned>(value.day()));
            break;
        case 'b':
            text += conventions.abbreviated_month_names.at(static_cast<unsigned>(value.month()) - 1);
            return;
        case 'B':
            text += full_date_month(conventions, static_cast<unsigned>(value.month()) - 1);
            return;
        case '%':
            text += '%';
            return;
        }

        text += localize_digits(number, calendar_digits(conventions));
    });
}

std::string normalize_date_text(std::string_view text, const locale& conventions) {
    auto normalized = ascii_digits(text, calendar_digits(conventions));
    constexpr std::array marks{std::string_view("\u061c"), std::string_view("\u200e"), std::string_view("\u200f"), std::string_view("\u2066"), std::string_view("\u2067"), std::string_view("\u2068"), std::string_view("\u2069")};

    for (const auto mark : marks) {
        for (auto position = normalized.find(mark); position != std::string::npos; position = normalized.find(mark, position)) {
            normalized.erase(position, mark.size());
        }
    }

    return normalized;
}

bool is_date_space(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

void skip_date_spaces(std::string_view& text) {
    while (!text.empty() && is_date_space(text.front())) {
        text.remove_prefix(1);
    }
}

// Reads one to width ASCII digits.
std::optional<unsigned> read_date_number(std::string_view& text, std::size_t width) {
    std::size_t length = 0;

    while (length < width && length < text.size() && text[length] >= '0' && text[length] <= '9') {
        ++length;
    }

    if (length == 0) {
        return std::nullopt;
    }

    unsigned value = 0;
    std::from_chars(text.data(), text.data() + length, value);
    text.remove_prefix(length);
    return value;
}

bool equal_ignoring_ascii_case(std::string_view left, std::string_view right) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::ranges::equal(left, right, {}, lower, lower);
}

// Matches the longest full or abbreviated month name, in the locale or in English, ignoring ASCII case.
std::optional<unsigned> read_month_name(std::string_view& text, const locale& conventions) {
    std::size_t matched_length = 0;
    unsigned matched_month = 0;

    for (const auto* names : {&conventions, &default_locale()}) {
        for (std::size_t month = 0; month < names->month_names.size(); ++month) {
            for (const auto* name : {&names->month_names.at(month), &names->date_month_names.at(month), &names->abbreviated_month_names.at(month)}) {
                const auto normalized = normalize_date_text(*name, conventions);

                if (normalized.size() > matched_length && text.size() >= normalized.size() && equal_ignoring_ascii_case(text.substr(0, normalized.size()), normalized)) {
                    matched_length = normalized.size();
                    matched_month = static_cast<unsigned>(month) + 1;
                }
            }
        }
    }

    if (matched_length == 0) {
        return std::nullopt;
    }

    text.remove_prefix(matched_length);
    return matched_month;
}

struct date_fields {
    std::optional<unsigned> year;
    std::optional<unsigned> month;
    std::optional<unsigned> day;
};

// Stores a parsed field. A field read twice must have the same value both times.
bool store_date_field(std::optional<unsigned>& field, std::optional<unsigned> value) {
    if (!value || (field && *field != *value)) {
        return false;
    }

    field = value;
    return true;
}

bool read_date_token(std::string_view& text, char token, date_fields& fields, const locale& conventions) {
    const auto literal = [&](char c) {
        if (text.empty() || text.front() != c) {
            return false;
        }

        text.remove_prefix(1);
        return true;
    };

    switch (token) {
    case 'F':
        return store_date_field(fields.year, read_date_number(text, 4)) && literal('-') && store_date_field(fields.month, read_date_number(text, 2)) &&
               literal('-') && store_date_field(fields.day, read_date_number(text, 2));
    case 'Y':
        return store_date_field(fields.year, read_date_number(text, 4));
    case 'm':
    case 'o':
        return store_date_field(fields.month, read_date_number(text, 2));
    case 'd':
    case 'e':
        return store_date_field(fields.day, read_date_number(text, 2));
    case 'b':
    case 'B':
        return store_date_field(fields.month, read_month_name(text, conventions));
    case '%':
        return literal('%');
    default:
        return false;
    }
}

export std::optional<std::chrono::year_month_day> parse_date(std::string_view text, const std::string& pattern, const locale& conventions = default_locale()) {
    if (!valid_date_pattern(pattern)) {
        return std::nullopt;
    }

    const auto normalized_text = normalize_date_text(text, conventions);
    const auto normalized_pattern = normalize_date_text(pattern, conventions);
    std::string_view remaining = normalized_text;
    std::string_view format = normalized_pattern;
    date_fields fields;
    skip_date_spaces(remaining);

    while (!format.empty()) {
        const char c = format.front();
        format.remove_prefix(1);

        if (c == '%') {
            if (format.empty() || !read_date_token(remaining, format.front(), fields, conventions)) {
                return std::nullopt;
            }

            format.remove_prefix(1);
        } else if (is_date_space(c)) {
            skip_date_spaces(remaining);
        } else if (!remaining.empty() && remaining.front() == c) {
            remaining.remove_prefix(1);
        } else {
            return std::nullopt;
        }
    }

    skip_date_spaces(remaining);

    if (!remaining.empty() || !fields.year || !fields.month || !fields.day) {
        return std::nullopt;
    }

    const std::chrono::year_month_day day{std::chrono::year(static_cast<int>(*fields.year)), std::chrono::month(*fields.month), std::chrono::day(*fields.day)};
    return day.ok() ? std::optional(day) : std::nullopt;
}

export struct clock_text {
    std::string hours;
    std::string minutes;
    std::optional<std::string> period;

    std::string text(const locale& conventions) const {
        auto result = hours + conventions.time_separator + minutes;

        if (period) {
            if (conventions.day_period_first) {
                return *period + conventions.day_period_separator + result;
            }

            result += conventions.day_period_separator;
            result += *period;
        }

        return result;
    }
};

export clock_text format_clock_text(std::chrono::minutes value, hour_cycle cycle, std::string_view am, std::string_view pm, const locale& conventions) {
    require(value >= std::chrono::minutes{0} && value < std::chrono::hours{24}, "A time of day must be from midnight to before the next one.");
    const auto hours = value.count() / 60;
    const bool twelve = cycle == hour_cycle::h12;
    const bool padded = cycle == conventions.hour_cycle ? conventions.pad_hour.value_or(!twelve) : !twelve;
    const auto shown_hour = twelve ? (hours + 11) % 12 + 1 : hours;
    return {
        localize_digits(padded ? std::format("{:02}", shown_hour) : std::to_string(shown_hour), calendar_digits(conventions)),
        localize_digits(std::format("{:02}", value.count() % 60), calendar_digits(conventions)),
        twelve ? std::optional(std::string(hours < 12 ? am : pm)) : std::nullopt,
    };
}

export const signal<aqr::locale>& default_locale_source() {
    thread_local const signal<aqr::locale> source(system_locale());
    return source;
}

}

const locale& default_locale() {
    static const locale defaults;
    return defaults;
}

/**
    Returns the application's locale: the system's regional conventions, or the one `set_locale`
    chose. Effects, computed values and bound functions that call it update when it changes.
*/
export const locale& current_locale() {
    return detail::default_locale_source()();
}

/** Selects the locale for the whole application. Every window and control follows it. */
export void set_locale(locale conventions) {
    const auto& source = detail::default_locale_source();

    if (untracked(source) != conventions) {
        source.set(std::move(conventions));
    }
}

/** Selects the bundled locale for a regional tag, as `locale_for` does. */
export void set_locale(std::string_view tag) {
    set_locale(locale_for(tag));
}

/** Follows the user's regional settings again. An unavailable setting uses the fallback tag, as in `system_locale`. */
export void use_system_locale(std::string_view fallback = {}) {
    set_locale(system_locale(fallback));
}

/** Formats a number using the locale's separators and grouping. Floating-point values can specify a fixed number of fraction digits. */
export template <detail::plain_number Value>
std::string format_number(Value value, const locale& conventions, std::optional<int> fraction_digits = std::nullopt) {
    detail::require(!fraction_digits || *fraction_digits >= 0, "The number of fraction digits must be nonnegative.");

    if constexpr (std::floating_point<Value>) {
        detail::require(std::isfinite(value), "The number to format must be finite.");
    }

    const std::string_view group = conventions.group_separator == conventions.decimal_separator ? std::string_view{} : conventions.group_separator;
    return detail::format_local_number(value, fraction_digits, conventions.decimal_separator, group, conventions);
}

std::string format_date(std::chrono::year_month_day value, const locale& conventions, date_style style) {
    return detail::format_date_pattern(value, style == date_style::long_date ? conventions.long_date_format : conventions.date_format, conventions);
}

std::string format_time(std::chrono::minutes value, const locale& conventions) {
    return detail::format_clock_text(value, conventions.hour_cycle, conventions.am, conventions.pm, conventions).text(conventions);
}

}
