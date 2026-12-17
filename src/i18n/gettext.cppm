export module aqr.i18n:gettext;

import std;
import aqr.core;

namespace aqr {

namespace detail {
struct language_selection;
}

/** A contextual catalog entry and its translated forms, ordered by the catalog's plural rule. */
export struct translation_entry {
    std::string context;
    std::string source;
    std::vector<std::string> forms;
};

/** The translated messages and plural rule for one language. */
export struct translation_locale {
    std::string language;
    std::size_t (*plural_index)(std::uint64_t) noexcept = nullptr;
    std::vector<translation_entry> entries;
};

/** A bundle of translations compiled from the application's catalogs. */
export class translation_catalog {
public:
    translation_catalog() = default;
    /** Takes ownership of the supplied language catalogs. */
    explicit translation_catalog(std::vector<translation_locale> locales);

    /** Looks up a message in a language and its fallback languages. */
    std::optional<std::string> find(std::string_view lang, std::string_view context, std::string_view source, std::optional<std::uint64_t> count = {}) const;

private:
    friend struct detail::language_selection;

    const translation_locale* find_locale(std::string_view tag) const;
    std::vector<translation_locale> locales_;
};

/** Replacement wording for one AquariTK message, identified by its catalog context and source text. */
export struct translation_override {
    std::string context;
    std::string source;
    std::string text;

    bool operator==(const translation_override&) const = default;
};

/** Partial replacement wording for the built-in controls of a window or subtree. */
export using translation_overrides = std::vector<translation_override>;

/** Installs the application's generated bundle. Existing translation bindings follow the new bundle. */
export void set_translation_catalog(translation_catalog catalog);

/** Selects the UI language. An empty tag selects English. */
export void set_language(std::string_view tag);

/** Restores the user's preferred UI language. If none is available, selects the fallback tag. */
export void use_system_language(std::string_view fallback = "en");

/**
    Returns the selected UI language, normalized to a hyphen-separated, lowercase tag. Effects,
    computed values and bound functions that call it update when it changes.
*/
export const std::string& language();

namespace detail {

const translation_catalog& builtin_catalog();

export std::string library_tr(std::string_view context, std::string_view source, const translation_overrides& overrides = {});

std::string normalize_language(std::string_view tag) {
    std::string result;

    for (const char c : tag) {
        if (c == '.' || c == '@') {
            break;
        }

        if (c >= 'A' && c <= 'Z') {
            result += static_cast<char>(c + ('a' - 'A'));
        } else {
            result += c == '_' ? '-' : c;
        }
    }

    return result.empty() ? std::string("en") : result;
}

std::string_view parent_language(std::string_view tag) {
    const auto separator = tag.rfind('-');
    return separator == std::string_view::npos ? std::string_view() : tag.substr(0, separator);
}

struct language_selection {
    language_selection() { update_from_system(); }

    void update_from_system() const {
        if (!follow_system) {
            return;
        }

        const auto& installed = untracked(catalog);
        const auto& available = installed && !installed->locales_.empty() ? *installed : builtin_catalog();

        for (const auto& preference : system_ui_languages()) {
            auto tag = normalize_language(preference);

            for (std::string_view candidate = tag; !candidate.empty(); candidate = parent_language(candidate)) {
                if (candidate == "en" || available.find_locale(candidate)) {
                    selected.set(std::move(tag));
                    return;
                }
            }
        }

        selected.set(fallback);
    }

    signal<std::string> selected{"en"};
    signal<std::shared_ptr<const translation_catalog>> catalog{nullptr};
    std::string fallback = "en";
    bool follow_system = true;
};

language_selection& ui_language() {
    thread_local language_selection selection;
    return selection;
}

std::string library_tr(std::string_view context, std::string_view source, const translation_overrides& overrides) {
    const auto& tag = ui_language().selected();
    const auto found = std::ranges::find_if(overrides, [&](const translation_override& entry) { return entry.context == context && entry.source == source; });

    if (found != overrides.end()) {
        return found->text;
    }

    return builtin_catalog().find(tag, context, source).value_or(std::string(source));
}

std::optional<std::string> lookup_message(std::string_view context, std::string_view source, std::optional<std::uint64_t> count) {
    const auto& current = ui_language();
    const auto& tag = current.selected();
    const auto& catalog = current.catalog();
    return catalog ? catalog->find(tag, context, source, count) : std::nullopt;
}

std::string format_message(std::string_view source, const std::optional<std::string>& translated, std::format_args args) {
    if (translated) {
        return std::vformat(*translated, args);
    }

    return std::vformat(source, args);
}

template <class T>
auto capture_translation_argument(T&& value) {
    if constexpr (std::convertible_to<T, std::string_view>) {
        return std::string(std::string_view(value));
    } else {
        return std::decay_t<T>(std::forward<T>(value));
    }
}

template <class T>
decltype(auto) translation_argument(T& source) {
    if constexpr (std::invocable<T&>) {
        return std::invoke(source);
    } else {
        return (source);
    }
}

template <class... Args>
auto translated_message(std::string_view context, std::string_view source, Args&&... args) {
    return [context = std::string(context), source = std::string(source), ... args = capture_translation_argument(std::forward<Args>(args))]() mutable {
        const auto translated = lookup_message(context, source, std::nullopt);

        if constexpr (sizeof...(Args) == 0) {
            return translated.value_or(source);
        } else {
            auto values = std::tuple{translation_argument(args)...};
            return std::apply([&](auto&... values) { return format_message(source, translated, std::make_format_args(values...)); }, values);
        }
    };
}

}

translation_catalog::translation_catalog(std::vector<translation_locale> locales) : locales_(std::move(locales)) {
    for (auto& locale : locales_) {
        locale.language = detail::normalize_language(locale.language);
        std::ranges::sort(locale.entries, {}, [](const translation_entry& entry) { return std::tie(entry.context, entry.source); });
    }

    std::ranges::sort(locales_, {}, &translation_locale::language);
}

std::optional<std::string> translation_catalog::find(std::string_view lang, std::string_view context, std::string_view source, std::optional<std::uint64_t> count) const {
    const auto normalized = detail::normalize_language(lang);

    for (std::string_view candidate = normalized; !candidate.empty(); candidate = detail::parent_language(candidate)) {
        if (const auto* locale = find_locale(candidate)) {
            const auto key = std::tuple{context, source};
            const auto message = std::ranges::lower_bound(locale->entries, key, {}, [](const translation_entry& entry) {
                return std::tuple<std::string_view, std::string_view>{entry.context, entry.source};
            });

            if (message != locale->entries.end() && message->context == context && message->source == source) {
                const std::size_t index = count && locale->plural_index ? locale->plural_index(*count) : 0;

                if (index < message->forms.size() && !message->forms[index].empty()) {
                    return message->forms[index];
                }
            }
        }
    }

    return std::nullopt;
}

const translation_locale* translation_catalog::find_locale(std::string_view tag) const {
    const auto locale = std::ranges::lower_bound(locales_, tag, {}, &translation_locale::language);
    return locale != locales_.end() && locale->language == tag ? &*locale : nullptr;
}

void set_translation_catalog(translation_catalog catalog) {
    const auto& current = detail::ui_language();
    current.catalog.set(std::make_shared<const translation_catalog>(std::move(catalog)));
    current.update_from_system();
}

void set_language(std::string_view tag) {
    auto& current = detail::ui_language();
    current.follow_system = false;
    current.selected.set(detail::normalize_language(tag));
}

void use_system_language(std::string_view fallback) {
    auto& current = detail::ui_language();
    current.fallback = detail::normalize_language(fallback);
    current.follow_system = true;
    current.update_from_system();
}

const std::string& language() {
    return detail::ui_language().selected();
}

/** Returns a text binding for an application message. Arguments can be values or callable sources. */
export template <class... Args>
auto tr(std::string_view source, Args&&... args) {
    return detail::translated_message({}, source, std::forward<Args>(args)...);
}

/** Returns a text binding for a message whose meaning is identified by a translator context. */
export template <class... Args>
auto trc(std::string_view context, std::string_view source, Args&&... args) {
    return detail::translated_message(context, source, std::forward<Args>(args)...);
}

/** Returns a plural text binding. The nonnegative count is argument zero, followed by any other arguments. */
export template <class Count, class... Args>
auto trn(std::string_view singular, std::string_view plural, Count&& count, Args&&... args) {
    return [singular = std::string(singular), plural = std::string(plural), count = std::decay_t<Count>(std::forward<Count>(count)),
            ... args = detail::capture_translation_argument(std::forward<Args>(args))]() mutable {
        const auto value = detail::translation_argument(count);
        static_assert(std::integral<std::remove_cv_t<decltype(value)>>);
        if constexpr (std::signed_integral<std::remove_cv_t<decltype(value)>>) {
            detail::require(value >= 0, "A translation count must be nonnegative.");
        }

        const auto n = static_cast<std::uint64_t>(value);
        const auto translated = detail::lookup_message({}, singular, n);
        auto values = std::tuple{n, detail::translation_argument(args)...};
        return std::apply([&](auto&... values) { return detail::format_message(n == 1 ? singular : plural, translated, std::make_format_args(values...)); }, values);
    };
}

}
