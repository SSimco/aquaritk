module;

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <time.h>

module aqr.core;

import std;
import :locale_data;

namespace aqr {

namespace detail {

#ifndef _WIN32
std::string_view locale_environment(const char* name) {
    const auto* value = std::getenv(name);
    return value ? std::string_view(value) : std::string_view();
}

std::string_view locale_environment(std::initializer_list<const char*> names) {
    for (const auto* name : names) {
        if (const auto value = locale_environment(name); !value.empty()) {
            return value;
        }
    }

    return {};
}
#else
std::string ascii_tag(std::wstring_view name) {
    std::string tag;
    tag.reserve(name.size());

    for (const wchar_t c : name) {
        tag.push_back(static_cast<char>(c));
    }

    return tag;
}
#endif

std::vector<std::string> system_ui_languages() {
    std::vector<std::string> languages;
#ifdef _WIN32
    ULONG count = 0;
    ULONG size = 0;

    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size)) {
        std::wstring buffer(size, L'\0');

        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size)) {
            const wchar_t* next = buffer.data();

            for (ULONG i = 0; i < count; ++i) {
                const std::wstring_view name(next);
                languages.push_back(ascii_tag(name));
                next += name.size() + 1;
            }
        }
    }
#else
    const auto messages = locale_environment({"LC_ALL", "LC_MESSAGES", "LANG"});
    const auto language = messages.substr(0, messages.find_first_of(".@"));

    if (language != "C" && language != "POSIX") {
        for (const auto entry : locale_environment("LANGUAGE") | std::views::split(':')) {
            if (!entry.empty()) {
                languages.emplace_back(entry.begin(), entry.end());
            }
        }

        if (!messages.empty()) {
            languages.emplace_back(messages);
        }
    }
#endif
    return languages;
}

const locale_record* find_locale_record(std::string_view tag) {
    std::string normalized(tag.substr(0, tag.find_first_of(".@")));
    std::ranges::transform(normalized, normalized.begin(), [](char c) {
        if (c >= 'A' && c <= 'Z') {
            return static_cast<char>(c + ('a' - 'A'));
        }

        return c == '_' ? '-' : c;
    });
    std::string_view candidate(normalized);
    const auto records = locale_records();

    while (!candidate.empty()) {
        const auto found = std::ranges::lower_bound(records, candidate, {}, &locale_record::key);

        if (found != records.end() && found->key == candidate) {
            return std::to_address(found);
        }

        const auto separator = candidate.rfind('-');

        if (separator == std::string_view::npos) {
            break;
        }

        candidate = candidate.substr(0, separator);
    }

    return nullptr;
}

digit_grouping grouping_for(const number_data& number) {
    return {number.primary, number.secondary, number.minimum};
}

locale make_locale(const locale_record& data) {
    locale result;
    result.direction = data.rtl ? layout_direction::right_to_left : layout_direction::left_to_right;
    result.first_weekday = std::chrono::weekday(data.first_weekday);
    result.hour_cycle = data.clock.twelve_hours ? hour_cycle::h12 : hour_cycle::h24;
    result.decimal_separator = data.number.decimal;
    result.group_separator = data.number.group;
    result.grouping = grouping_for(data.number);
    result.negative_prefix = data.negative_prefix;
    result.date_format = data.short_date;
    result.long_date_format = data.long_date;
    result.language = data.tag;
    result.am = data.clock.am;
    result.pm = data.clock.pm;
    result.time_separator = data.clock.separator;
    result.day_period_separator = data.clock.period_separator;
    result.day_period_first = data.clock.period_first;
    result.pad_hour = data.clock.pad_hour;
    std::ranges::copy(data.digits, result.digits.begin());
    std::ranges::copy(data.months.standalone, result.month_names.begin());
    std::ranges::copy(data.months.abbreviated, result.abbreviated_month_names.begin());
    std::ranges::copy(data.months.full, result.date_month_names.begin());
    std::ranges::copy(data.weekdays, result.weekday_names.begin());
    return result;
}

}

const locale& locale_for(std::string_view tag) {
    const auto* data = detail::find_locale_record(tag);

    if (!data) {
        return default_locale();
    }

    static std::mutex mutex;
    static std::map<std::string_view, locale> locales;
    const std::lock_guard lock(mutex);
    const auto found = locales.find(data->key);
    return found == locales.end() ? locales.emplace(data->key, detail::make_locale(*data)).first->second : found->second;
}

locale system_locale(std::string_view fallback) {
    const auto conventions = [fallback](std::string_view tag) -> const locale& {
        const auto& regional = locale_for(tag);
        return &regional == &default_locale() ? locale_for(fallback) : regional;
    };
#ifdef _WIN32
    std::array<wchar_t, LOCALE_NAME_MAX_LENGTH> buffer{};
    const int length = GetUserDefaultLocaleName(buffer.data(), static_cast<int>(buffer.size()));
    const std::string tag = detail::ascii_tag({buffer.data(), static_cast<std::size_t>(length > 0 ? length - 1 : 0)});
    const auto& number = conventions(tag);
    const auto& monetary = number;
    auto result = number;
#else
    const auto& date_time = conventions(detail::locale_environment({"LC_ALL", "LC_TIME", "LANG"}));
    const auto& number = conventions(detail::locale_environment({"LC_ALL", "LC_NUMERIC", "LANG"}));
    const auto& monetary = conventions(detail::locale_environment({"LC_ALL", "LC_MONETARY", "LANG"}));
    auto result = date_time;
    result.direction = conventions(detail::locale_environment({"LC_ALL", "LANG"})).direction;
    result.decimal_separator = number.decimal_separator;
    result.group_separator = number.group_separator;
    result.grouping = number.grouping;
    result.negative_prefix = number.negative_prefix;
    result.digits = number.digits;

    if (date_time.digits != number.digits) {
        result.date_time_digits = date_time.digits;
    }
#endif

    if (!monetary.language.empty() || &monetary != &number) {
        result.monetary_locale = monetary.language;
    }

    result.language.clear();
    return result;
}

std::string format_currency(long double amount, std::string_view currency, const locale& conventions) {
    const auto uppercase = [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - ('a' - 'A')) : c; };
    std::string code;
    std::ranges::transform(currency, std::back_inserter(code), uppercase);
    detail::require(code.size() == 3 && std::ranges::all_of(code, [](char c) { return c >= 'A' && c <= 'Z'; }), "A currency code must be three ASCII letters.");
    const auto precision = std::ranges::find(detail::currency_fraction_digits, std::string_view(code), &detail::currency_precision::code);
    const int digits = precision == std::ranges::end(detail::currency_fraction_digits) ? 2 : precision->digits;
    const auto& numeric = conventions.monetary_locale ? locale_for(*conventions.monetary_locale) : conventions;
    const auto* regional = detail::find_locale_record(numeric.language);
    const auto& data = regional ? *regional : *detail::find_locale_record("en-US");
    const auto affix = std::ranges::find(data.currencies, std::string_view(code), &detail::currency_data::code);
    const bool negative = amount < 0;
    const auto pattern = affix == data.currencies.end()
                             ? (negative ? data.currency_negative : data.currency_positive)
                             : (negative ? affix->negative : affix->positive);
    detail::require(std::isfinite(amount), "The currency amount to format must be finite.");
    const std::string_view decimal = numeric.decimal_separator == data.number.decimal ? data.currency_number.decimal : std::string_view(numeric.decimal_separator);
    const std::string_view group = numeric.group_separator == data.number.group ? data.currency_number.group : std::string_view(numeric.group_separator);
    const auto grouping = numeric.grouping == detail::grouping_for(data.number) ? detail::grouping_for(data.currency_number) : numeric.grouping;
    const auto number = detail::localize_digits(detail::format_number(std::abs(amount), digits, decimal, decimal == group ? std::string_view{} : group, grouping), numeric.digits);
    return detail::expand_pattern(pattern, [&](std::string& result, char token) {
        switch (token) {
        case 'n':
            result += number;
            break;
        case 'c':
            result += code;
            break;
        case '%':
            result += '%';
            break;
        }
    });
}

std::chrono::local_seconds to_local(std::chrono::system_clock::time_point time) {
    const auto seconds = std::chrono::floor<std::chrono::seconds>(time);
    const auto value = std::chrono::system_clock::to_time_t(seconds);
    std::tm local{};
#ifdef _WIN32
    const bool converted = ::localtime_s(&local, &value) == 0;
#else
    const bool converted = ::localtime_r(&value, &local) != nullptr;
#endif

    if (!converted) {
        return std::chrono::local_seconds{seconds.time_since_epoch()};
    }

    const std::chrono::year_month_day day = std::chrono::year(local.tm_year + 1900) / (local.tm_mon + 1) / local.tm_mday;
    return std::chrono::local_days{day} + std::chrono::hours{local.tm_hour} + std::chrono::minutes{local.tm_min} +
           std::chrono::seconds{local.tm_sec};
}

}
