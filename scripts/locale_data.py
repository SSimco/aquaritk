import contextlib
import functools
import io
import json
import pathlib
import re
import sys
import tarfile
import urllib.request
import zipfile


PACKAGES = ["core", "dates-full", "numbers-full", "misc-full"]
DAYS = ["sun", "mon", "tue", "wed", "thu", "fri", "sat"]
NUMBER = re.compile(r"[#0][#,0]*(?:\.[#0]+)?")
PATTERN_TOKEN = re.compile(r"''|'(?:[^']|'')*'|([a-zA-Z])\1*|.", re.DOTALL)
INVISIBLE = re.compile("[\u00a0\u061c\u200e\u200f\u202f\u2066-\u2069]")


def open_local_package(source, package):
    name = f"cldr-{package}"
    files = sorted(source.glob(f"{name}-*.tgz"))
    if not files and (source / (name + ".tgz")).is_file():
        files = [source / (name + ".tgz")]
    if len(files) != 1:
        raise ValueError(f"Expected one {name} archive in {source}")
    return tarfile.open(files[0], "r:gz")


def open_release(source, resources):
    if source.is_dir():
        packages = {name: resources.enter_context(open_local_package(source, name)) for name in PACKAGES}
        return lambda package, path: packages[package].extractfile("package/" + path)

    if source.is_file():
        release = zipfile.ZipFile(source)
    else:
        version = str(source)
        url = f"https://github.com/unicode-org/cldr-json/releases/download/{version}/cldr-{version}-json-full.zip"
        with urllib.request.urlopen(url) as response:
            release = zipfile.ZipFile(io.BytesIO(response.read()))

    archive = resources.enter_context(release)
    return lambda package, path: archive.open(f"cldr-{package}/{path}")


def quote(text):
    return INVISIBLE.sub(lambda m: rf"\u{ord(m[0]):04x}", json.dumps(text, ensure_ascii=False))


def strings(values):
    return "{" + ", ".join(map(quote, values)) + "}"


def literal(text):
    return text.replace("%", "%%")


def tokens(pattern):
    if isinstance(pattern, dict):
        pattern = pattern["_value"]
    for match in PATTERN_TOKEN.finditer(pattern):
        value = match[0]
        if value == "''":
            yield False, "'"
        elif value.startswith("'"):
            yield False, value[1:-1].replace("''", "'")
        else:
            yield bool(match[1]), value


def date_pattern(pattern, short):
    parts = []
    for field, value in tokens(pattern):
        if not field:
            parts.append(literal(value))
        elif value[0] == "y":
            # Pickers display the full year even when the short pattern uses yy.
            parts.append("%Y")
        elif value[0] == "M":
            if len(value) >= 3:
                parts.append("%b" if len(value) == 3 else "%B")
            else:
                parts.append("%m" if short or len(value) == 2 else "%o")
        elif value[0] == "d":
            parts.append("%d" if short or len(value) == 2 else "%e")
        elif value[0] == "G":
            # year_month_day uses a signed Gregorian year.
            if parts and parts[-1].isspace():
                parts.pop()
        else:
            raise ValueError(f"Unrecognized date field {value!r}")
    return "".join(parts).strip()


def clock_data(calendar):
    formats = calendar["timeFormats"]
    native = list(tokens(formats["short"]))
    ascii_pattern = list(tokens(formats.get("short-alt-ascii", formats["short"])))
    if [value for field, value in ascii_pattern if field] == [value for field, value in native if field]:
        native = ascii_pattern
    hour_fields = "hHKk"
    native_hour = next(value for field, value in native if field and value[0] in hour_fields)
    twelve_hours = native_hour[0] in "hK"
    def by_field(parts, symbols): return next(i for i, (field, value) in enumerate(parts) if field and value[0] in symbols)
    def between(parts, first, last): return "".join(value for field, value in parts[first + 1:last] if not field)
    hour, minute = by_field(native, hour_fields), by_field(native, "m")
    twelve = native if twelve_hours else list(tokens(calendar["dateTimeFormats"]["availableFormats"]["hm"]))
    period = next((i for i, (field, value) in enumerate(twelve) if field and value[0] in "aBb"), None)
    period_hour, period_minute = by_field(twelve, hour_fields), by_field(twelve, "m")
    period_first = period is not None and period < period_hour
    period_separator = " "
    if period is not None:
        period_separator = between(twelve, period, period_hour) if period_first else between(twelve, period_minute, period)
    names = calendar["dayPeriods"]["format"]["abbreviated"]
    return [
        str(twelve_hours).lower(), str(period_first).lower(), str(len(native_hour) == 2).lower(),
        quote(between(native, hour, minute)), quote(period_separator), quote(names["am"]), quote(names["pm"]),
    ]


def number_data(pattern, decimal, group, minimum):
    skeleton = NUMBER.search(pattern)[0]
    groups = skeleton.split(".")[0].split(",")
    sizes = [len(value) for value in groups]
    primary = sizes[-1] if len(sizes) > 1 else 0
    secondary = sizes[-2] if len(sizes) > 2 else primary
    return [quote(decimal), quote(group), str(primary), str(secondary), str(minimum)]


def currency_pattern(pattern, alpha_pattern, spacing, symbol, minus, negative):
    positive, _, minus_pattern = pattern.partition(";")
    alpha_positive, _, alpha_negative = alpha_pattern.partition(";")
    template = minus_pattern if negative and minus_pattern else positive
    alpha = alpha_negative if negative and minus_pattern else alpha_positive
    number = NUMBER.search(template)
    prefix = template.index("¤") < number.start()
    letter = symbol[-1:].isalpha() if prefix else symbol[:1].isalpha()
    if letter and alpha:
        template = alpha
        number = NUMBER.search(template)

    before, after = template[:number.start()], template[number.end():]
    if letter and not alpha:
        if before.endswith("¤"):
            before += spacing.get("afterCurrency", {}).get("insertBetween", "\u00a0")
        if after.startswith("¤"):
            after = spacing.get("beforeCurrency", {}).get("insertBetween", "\u00a0") + after

    def affix(text):
        escaped = literal(text)
        if minus_pattern and negative:
            escaped = escaped.replace("-", literal(minus))
        return escaped.replace("¤", literal(symbol))

    before, after = affix(before), affix(after)
    if negative and not minus_pattern:
        before = literal(minus) + before
    return before + "%n" + after


def subtags(tag):
    pieces = tag.split("-")
    script = next((part for part in pieces[1:] if len(part) == 4 and part.isalpha()), "")
    region = next((part for part in pieces[1:] if len(part) == 2 or (len(part) == 3 and part.isdecimal())), "")
    return pieces[0], script, region


def maximize(tag, likely):
    language, script, region = subtags(tag)
    choices = [tag, "-".join(filter(None, (language, script))),
               "-".join(filter(None, (language, region))), language,
               "-".join(filter(None, ("und", script))), "und"]
    expanded = next(likely[key] for key in choices if key in likely)
    _, default_script, default_region = subtags(expanded)
    return language, script or default_script, region or default_region


def locale_tags(tags, likely):
    aliases = {tag: tag for tag in tags}
    for tag in sorted(tags, key=lambda tag: (-tag.count("-"), tag)):
        language, script, region = maximize(tag, likely)
        aliases.setdefault(f"{language}-{script}-{region}", tag)
        regional = f"{language}-{region}"
        if maximize(regional, likely)[1] == script:
            aliases.setdefault(regional, tag)
    return sorted(aliases.items(), key=lambda pair: pair[0].lower())


def intern(collection, value):
    if value not in collection:
        collection[value] = len(collection)
    return collection[value]


def generate(open_member):
    def read(package, path):
        with open_member(package, path) as source:
            return json.load(source)

    core, dates, numbers, misc = PACKAGES
    version = read(core, "package.json")["version"]
    if any(read(package, "package.json")["version"] != version for package in (dates, numbers, misc)):
        raise ValueError("All CLDR packages must come from the same release")
    tags = read(core, "availableLocales.json")["availableLocales"]["full"]
    likely = read(core, "supplemental/likelySubtags.json")["supplemental"]["likelySubtags"]
    weeks = read(core, "supplemental/weekData.json")["supplemental"]["weekData"]["firstDay"]
    systems = read(core, "supplemental/numberingSystems.json")["supplemental"]["numberingSystems"]
    fractions = read(core, "supplemental/currencyData.json")["supplemental"]["currencyData"]["fractions"]
    digits, months, weekdays, currencies = {}, {}, {}, {}

    @functools.cache
    def locale_fields(source_tag):
        def localized(archive, filename, key):
            return read(archive, f"main/{source_tag}/{filename}.json")["main"][source_tag][key]

        calendar = localized(dates, "ca-gregorian", "dates")["calendars"]["gregorian"]
        number = localized(numbers, "numbers", "numbers")
        symbols = localized(numbers, "currencies", "numbers")["currencies"]
        layout = localized(misc, "layout", "layout")["orientation"]["characterOrder"]
        system = number["defaultNumberingSystem"]
        if "_digits" not in systems[system]:
            system = "latn"
        digit_index = intern(digits, tuple(systems[system]["_digits"]))
        number_symbols = number[f"symbols-numberSystem-{system}"]
        minus = number_symbols["minusSign"]
        minimum = number["minimumGroupingDigits"]
        decimal = number[f"decimalFormats-numberSystem-{system}"]["standard"]
        currency = number[f"currencyFormats-numberSystem-{system}"]
        standard = currency["standard"]
        alpha = currency.get("standard-alphaNextToNumber", "")
        spacing = currency.get("currencySpacing", {})
        group = number_symbols["group"]
        point = number_symbols["decimal"]
        decimal_fields = number_data(decimal, point, group, minimum)
        currency_fields = number_data(standard, number_symbols.get("currencyDecimal", point), number_symbols.get("currencyGroup", group), minimum)

        def render(symbol, negative):
            return currency_pattern(standard, alpha, spacing, symbol, minus, negative)

        # Use an alphabetic sentinel to select currency spacing for unknown ISO codes.
        generic = [render("ZZZ", negative).replace("ZZZ", "%c") for negative in (False, True)]
        entries = []
        for code, names in sorted(symbols.items()):
            symbol = names.get("symbol", code)
            patterns = [render(symbol, negative) for negative in (False, True)]
            if patterns != [pattern.replace("%c", code) for pattern in generic]:
                entries.append((code, *patterns))
        currency_index = f"currencies_{intern(currencies, tuple(entries))}" if entries else "{}"
        month_index = intern(months, tuple(
            tuple(calendar["months"][context][width][str(month)] for month in range(1, 13))
            for context, width in (("format", "wide"), ("format", "abbreviated"), ("stand-alone", "wide"))
        ))
        weekday_index = intern(weekdays, tuple(calendar["days"]["format"]["short"][day] for day in DAYS))
        dates_short, dates_long = [quote(date_pattern(calendar["dateFormats"][style], style == "short")) for style in ("short", "long")]
        return (
            str(layout == "right-to-left").lower(), digit_index,
            f"{{{', '.join(decimal_fields)}}}, {quote(minus)}, months_{month_index}, weekdays_{weekday_index}",
            f"{dates_short}, {dates_long}, {{{', '.join(clock_data(calendar))}}}",
            f"{{{', '.join(currency_fields)}}}, {quote(generic[0])}, {quote(generic[1])}, {currency_index}",
        )

    rows = []
    generated_locale_tags = locale_tags(tags, likely)
    locale_count = len(generated_locale_tags)
    for tag, source_tag in generated_locale_tags:
        _, _, region = maximize(tag, likely)
        weekday = DAYS.index(weeks.get(region, weeks["001"]))
        rtl, digit_index, number, calendar, currency = locale_fields(source_tag)
        rows.extend([
            f"    {{{quote(tag.lower())}, {quote(tag)}, {rtl}, {weekday}, digits_{digit_index},",
            f"     {number},",
            f"     {calendar},",
            f"     {currency}}},",
        ])

    declarations = """// clang-format off

module;

#include "aqr_locale_config.hpp"

module aqr.core:locale_data;

import std;

namespace aqr::detail {

struct number_data {
    std::string_view decimal, group;
    std::size_t primary, secondary, minimum;
};

struct clock_data {
    bool twelve_hours, period_first, pad_hour;
    std::string_view separator, period_separator, am, pm;
};

struct currency_data {
    std::string_view code, positive, negative;
};

struct currency_precision {
    std::string_view code;
    int digits;
};

struct month_data {
    std::array<std::string_view, 12> full, abbreviated, standalone;
};

struct locale_record {
    std::string_view key, tag;
    bool rtl;
    unsigned first_weekday;
    const std::array<std::string_view, 10>& digits;
    number_data number;
    std::string_view negative_prefix;
    const month_data& months;
    const std::array<std::string_view, 7>& weekdays;
    std::string_view short_date, long_date;
    clock_data clock;
    number_data currency_number;
    std::string_view currency_positive, currency_negative;
    std::span<const currency_data> currencies;
};

namespace {
"""
    selection = """// clang-format on

constexpr std::array<std::string_view, AQR_LOCALE_COUNT> configured_locale_keys{AQR_LOCALE_KEYS};

[[maybe_unused]] consteval locale_record select_locale(std::string_view key) {
    const auto found = std::ranges::lower_bound(all_locale_records, key, {}, &locale_record::key);

    if (found == all_locale_records.end() || found->key != key) {
        throw std::invalid_argument{"Unknown locale tag in AQR_LOCALES"};
    }

    return *found;
}

template <std::size_t... indexes>
consteval auto select_locales(std::index_sequence<indexes...>) {
    return std::array<locale_record, sizeof...(indexes)>{select_locale(configured_locale_keys[indexes])...};
}

constexpr auto selected_locale_records = select_locales(std::make_index_sequence<configured_locale_keys.size()>{});

} // namespace

std::span<const locale_record> locale_records() {
    if constexpr (configured_locale_keys.empty()) {
        return all_locale_records;
    } else {
        return selected_locale_records;
    }
}

} // namespace aqr::detail
"""
    out = [f"// Generated by scripts/locale_data.py from Unicode CLDR {version}. Don't edit.", declarations]
    out.extend(f"constexpr std::array<std::string_view, 10> digits_{index}{strings(values)};" for values, index in digits.items())
    out.append("")
    out.extend(f"constexpr month_data months_{index}{{{', '.join(map(strings, values))}}};" for values, index in months.items())
    out.append("")
    out.extend(f"constexpr std::array<std::string_view, 7> weekdays_{index}{strings(values)};" for values, index in weekdays.items())
    out.append("")
    for values, index in currencies.items():
        out.append(f"constexpr std::array<currency_data, {len(values)}> currencies_{index}{{{{")
        out.extend(f"    {strings(entry)}," for entry in values)
        out.extend(["}};", ""])
    out.extend(["}", ""])
    out.append(f"constexpr std::array<currency_precision, {len(fractions)}> currency_fraction_digits{{{{")
    out.extend(f"    {{{quote(code)}, {value['_digits']}}}," for code, value in sorted(fractions.items())
               if code != "DEFAULT" and value["_digits"] != fractions["DEFAULT"]["_digits"])
    out.append("}};")
    out.append("")
    out.extend(["namespace {", "", f"constexpr std::array<locale_record, {locale_count}> all_locale_records{{{{", *rows, "}};", "", selection])
    target = pathlib.Path(__file__).resolve().parent.parent / "src" / "core" / "locale_data.cppm"
    target.write_text("\n".join(out), encoding="utf-8")
    print(f"Wrote {len(rows) // 4} locale records from CLDR {version}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with contextlib.ExitStack() as resources:
        generate(open_release(pathlib.Path(sys.argv[1]), resources))
