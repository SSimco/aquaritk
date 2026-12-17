#include <catch2/catch_test_macros.hpp>

#ifndef _WIN32
#include <stdlib.h>
#endif

import std;
import aqr;
#include "widgets_helpers.hpp"

aqr::translation_catalog i18n_test_catalog();

#ifndef _WIN32
namespace {

class scoped_locale_environment {
public:
    explicit scoped_locale_environment(std::initializer_list<std::pair<const char*, const char*>> values) {
        for (const auto& [name, value] : values) {
            const auto* previous = std::getenv(name);
            previous_.emplace_back(name, previous ? std::optional<std::string>(previous) : std::nullopt);
            setenv(name, value, 1);
        }
    }

    scoped_locale_environment(const scoped_locale_environment&) = delete;
    scoped_locale_environment& operator=(const scoped_locale_environment&) = delete;

    ~scoped_locale_environment() {
        for (const auto& [name, previous] : previous_) {
            if (previous) {
                setenv(name, previous->c_str(), 1);
            } else {
                unsetenv(name);
            }
        }
    }

private:
    std::vector<std::pair<const char*, std::optional<std::string>>> previous_;
};

}

TEST_CASE("i18n.system_formatting") {
    using namespace std::chrono_literals;

    const scoped_locale_environment environment{{"LC_ALL", ""}, {"LANG", "en_US.UTF-8"}, {"LC_TIME", "ar_EG.UTF-8"}, {"LC_NUMERIC", "de_DE.UTF-8"}, {"LC_MONETARY", "fr_FR.UTF-8"}};
    const auto conventions = aqr::system_locale();
    const auto date = 2026y / std::chrono::November / 3d;
    const auto& egyptian = aqr::locale_for("ar-EG");
    CHECK(aqr::format_date(date, conventions) == aqr::format_date(date, egyptian));
    CHECK(aqr::format_time(14h + 30min, conventions) == aqr::format_time(14h + 30min, egyptian));
    CHECK(aqr::format_number(1234.5, conventions, 2) == "1.234,50");
    CHECK(aqr::format_currency(1234.5, "EUR", conventions) == "1\u202f234,50\u00a0\u20ac");
    CHECK(conventions.direction == aqr::layout_direction::left_to_right);
    CHECK(conventions.language.empty());

    {
        const scoped_locale restore{aqr::untracked(aqr::current_locale)};
        aqr::use_system_locale();
        CHECK(aqr::current_locale() == conventions);
        aqr::set_locale("en-GB");
        CHECK(aqr::current_locale() == aqr::locale_for("en-GB"));
        aqr::use_system_locale();
        CHECK(aqr::current_locale() == conventions);
    }

    {
        const scoped_locale_environment override{{"LC_ALL", "en_US.UTF-8"}};
        const auto american = aqr::system_locale();
        CHECK(aqr::format_date(date, american) == "11/03/2026");
        CHECK(aqr::format_number(1234.5, american, 2) == "1,234.50");
    }

    const scoped_locale_environment unavailable{{"LC_ALL", "zz_ZZ.UTF-8"}};
    CHECK(aqr::system_locale() == aqr::default_locale());
    CHECK(aqr::format_date(date, aqr::system_locale("fr-CA")) == "2026-11-03");
}

TEST_CASE("i18n.system_language_overrides_and_fallbacks") {
    {
        const scoped_locale_environment environment{{"LC_ALL", ""}, {"LANG", "en_US.UTF-8"}, {"LC_MESSAGES", "fr_FR.UTF-8"}, {"LANGUAGE", "it_IT:fr_CA"}};
        aqr::set_translation_catalog(i18n_test_catalog());
        aqr::use_system_language();
        auto title = aqr::tr("Localization");
        CHECK(aqr::language() == "fr-ca");
        CHECK(title() == "Localisation");

        aqr::set_translation_catalog(aqr::translation_catalog({{"it", nullptr, {{"", "Localization", {"Localizzazione"}}}}}));
        CHECK(aqr::language() == "it-it");
        CHECK(title() == "Localizzazione");

        aqr::set_language("de-DE");
        aqr::set_translation_catalog(i18n_test_catalog());
        CHECK(aqr::language() == "de-de");
        CHECK(title() == "Lokalisierung");

        {
            const scoped_locale_environment no_language_list{{"LANGUAGE", ""}};
            aqr::use_system_language();
            CHECK(aqr::language() == "fr-fr");
        }

        const scoped_locale_environment portable{{"LC_ALL", "C.UTF-8"}};
        aqr::use_system_language("de-DE");
        CHECK(aqr::language() == "de-de");
        CHECK(title() == "Lokalisierung");
        aqr::set_language("");
        CHECK(aqr::language() == "en");
    }

    aqr::set_translation_catalog({});
    aqr::use_system_language();
    aqr::flush_updates();
}
#endif

TEST_CASE("i18n.regional_formatting") {
    using namespace std::chrono_literals;

    const auto date = 2026y / std::chrono::November / 3d;
    const auto& english = aqr::locale_for("en_US");
    const auto& french = aqr::locale_for("fr");
    const auto& german = aqr::locale_for("de-DE");
    const auto& romanian = aqr::locale_for("ro-RO");

    CHECK(english.first_weekday == std::chrono::Sunday);
    CHECK(french.first_weekday == std::chrono::Monday);
    CHECK(aqr::locale_for("zz-ZZ") == aqr::default_locale());
    CHECK(aqr::format_date(date, english) == "11/03/2026");
    CHECK(aqr::format_date(date, french) == "03/11/2026");
    CHECK(aqr::format_date(date, german, aqr::date_style::long_date) == "3. November 2026");
    CHECK(aqr::format_date(date, romanian, aqr::date_style::long_date) == "3 noiembrie 2026");
    CHECK(aqr::format_time(0min, english) == "12:00 AM");
    CHECK(aqr::format_time(14h + 30min, french) == "14:30");
    CHECK(aqr::format_number(1234.5, french, 2) == "1\u202f234,50");
    CHECK(aqr::format_number(1234, german) == "1.234");
    CHECK(aqr::format_currency(-1234.5, "EUR", french) == "-1\u202f234,50\u00a0\u20ac");
    CHECK(aqr::format_currency(1234, "JPY", english) == "\u00a51,234");
    CHECK(aqr::format_currency(1234.5, "RON", romanian) == "1.234,50\u00a0RON");
    CHECK(aqr::format_currency(1.25, "BHD", english) == "BHD\u00a01.250");
}

TEST_CASE("i18n.regional_digits_and_grouping") {
    using namespace std::chrono_literals;

    const auto date = 2026y / std::chrono::November / 3d;
    const auto& british = aqr::locale_for("en-GB");
    const auto& canadian = aqr::locale_for("fr-CA");
    const auto& hindi = aqr::locale_for("hi-IN");
    const auto& spanish = aqr::locale_for("es-ES");
    const auto& arabic = aqr::locale_for("ar-EG");
    const auto& taiwanese = aqr::locale_for("zh-TW");

    CHECK(aqr::format_date(date, british) == "03/11/2026");
    CHECK(aqr::format_time(1h + 5min, british) == "01:05");
    CHECK(aqr::format_date(date, canadian) == "2026-11-03");
    CHECK(aqr::format_time(1h + 5min, canadian) == "01 h 05");
    CHECK(aqr::format_number(12345678, hindi) == "1,23,45,678");
    CHECK(aqr::format_number(1234, spanish) == "1234");
    CHECK(aqr::format_number(12345, spanish) == "12.345");
    CHECK(aqr::format_number(1234.5, arabic) == "١٬٢٣٤٫٥");
    CHECK(aqr::format_time(14h + 30min, taiwanese) == "下午2:30");
}

TEST_CASE("i18n.mounted_text_follows_bundle_and_language") {
    const auto previous_language = aqr::language();
    aqr::set_language("en");
    aqr::set_translation_catalog({});
    const auto title = aqr::label(aqr::tr("Localization"));
    aqr::detail::element_access::mount(title, aqr::signal(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(title.text() == "Localization");

    aqr::set_language("de_DE");
    aqr::set_translation_catalog(i18n_test_catalog());
    aqr::flush_updates();
    CHECK(aqr::language() == "de-de");
    CHECK(title.text() == "Lokalisierung");

    aqr::set_language("fr-FR");
    aqr::flush_updates();
    CHECK(title.text() == "Localisation");

    aqr::set_language("ja");
    aqr::flush_updates();
    CHECK(title.text() == "Localization");
    aqr::detail::element_access::unmount(title);
    aqr::set_language(previous_language);
    aqr::set_translation_catalog({});
    aqr::flush_updates();
}

TEST_CASE("i18n.plural_counts_and_contexts") {
    const auto previous_language = aqr::language();
    const auto plural_index = [](std::uint64_t count) noexcept -> std::size_t {
        if (count == 1) {
            return 0;
        }

        return count < 5 ? 1 : 2;
    };
    aqr::set_language("test");
    aqr::set_translation_catalog(aqr::translation_catalog({
        {"test", plural_index, {{"", "{0} item", {"One item", "{0} items (few)", "{0} items (many)"}}}},
    }));
    aqr::signal count = 1;
    const auto text = aqr::label(aqr::trn("{0} item", "{0} items", count));
    aqr::detail::element_access::mount(text, aqr::signal(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(text.text() == "One item");
    count.set(2);
    aqr::flush_updates();
    CHECK(text.text() == "2 items (few)");
    count.set(20);
    aqr::flush_updates();
    CHECK(text.text() == "20 items (many)");
    count.set(0);
    aqr::flush_updates();
    CHECK(text.text() == "0 items (few)");

    aqr::set_language("fr");
    aqr::set_translation_catalog(i18n_test_catalog());
    aqr::flush_updates();
    CHECK(text.text() == "0 article");
    CHECK(aqr::trc("shipping speed", "Standard")() == "Normale");
    CHECK(aqr::tr("Standard")() == "Standard");
    CHECK(aqr::tr("{0} {1}", std::string("One"), 2)() == "One 2");
    aqr::detail::element_access::unmount(text);
    aqr::set_language(previous_language);
    aqr::set_translation_catalog({});
    aqr::flush_updates();
}
