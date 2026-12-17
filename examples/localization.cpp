import aqr;
import std;

enum class speed {
    standard,
    express,
};

enum class language {
    english,
    french,
    german,
};

struct language_settings {
    std::string_view native_name;
    std::string_view tag;
};

language_settings settings(language value) {
    constexpr std::array languages{
        language_settings{"English", "en-US"},
        language_settings{"Fran\u00e7ais", "fr-FR"},
        language_settings{"Deutsch", "de-DE"},
    };
    return languages.at(std::to_underlying(value));
}

// --8<-- [start:declare]
aqr::translation_catalog localization_catalog();
// --8<-- [end:declare]

int main(int, char**) {
    using namespace std::chrono_literals;

    // --8<-- [start:install]
    aqr::set_translation_catalog(localization_catalog());
    // --8<-- [end:install]
    aqr::signal current = language::english;
    aqr::signal quantity = 3;
    aqr::signal price = 1249.5;
    aqr::signal shipping = speed::standard;
    aqr::signal gift = false;
    aqr::signal wrap_color = aqr::rgb(0xcf222e);
    aqr::signal day = 2026y / std::chrono::November / 12d;
    aqr::signal time = std::chrono::minutes{14 * 60 + 30};

    constexpr std::string_view currency = "EUR";
    const aqr::effect select_language([=] {
        const auto tag = settings(current()).tag;
        aqr::set_language(tag);
        aqr::set_locale(tag);
    });

    const auto total = aqr::computed([=] { return quantity() * price() + (shipping() == speed::express ? 15.0 : 0.0) + (gift() ? 4.5 : 0.0); });

    auto summarize = aqr::tr(
        "{0}, {1} in total, delivered on {2} at {3}.",
        aqr::trn("{0} item", "{0} items", quantity),
        [=] { return aqr::format_currency(total(), currency, aqr::current_locale()); },
        [=] { return aqr::format_date(day(), aqr::current_locale(), aqr::date_style::long_date); },
        [=] { return aqr::format_time(time(), aqr::current_locale()); }
    );
    aqr::signal announcement = std::string{};
    aqr::timer pending_announcement;
    const aqr::effect announce_summary([&, first = true]() mutable {
        std::ignore = std::tuple(quantity(), price(), shipping(), gift(), day(), time());

        if (std::exchange(first, false)) {
            return;
        }

        pending_announcement = aqr::after(500ms, [=]() mutable { announcement.set(summarize()); });
    });

    const auto quantity_label = aqr::label(aqr::tr("Quantity"));
    const auto price_label = aqr::label(aqr::tr("Unit price"));
    const auto language_label = aqr::label(aqr::tr("Language"));

    const auto order =
        aqr::column()
            .spacing(8)
            .children({
                aqr::row()
                    .cross_alignment(aqr::cross_alignment::center)
                    .spacing(8)
                    .children({
                        quantity_label,
                        aqr::number_input(quantity).min(0).max(99).step_buttons().labelled_by(quantity_label),
                        aqr::button(aqr::tr("Add one")).on_click([=] { quantity.set(quantity() + 1); }),
                        aqr::button(aqr::tr("Clear")).on_click([=] { quantity.set(0); }),
                    }),
                aqr::row().spacing(8).children({
                    price_label,
                    aqr::number_input(price)
                        .labelled_by(price_label)
                        .min(0.0)
                        .step(10.0)
                        .precision(2)
                        .grouping()
                        .suffix(std::string(currency)),
                }),
                aqr::radio_group(shipping, {speed::standard, speed::express}, [](const speed& value) {
                    return value == speed::express ? aqr::tr("Express")() : aqr::trc("shipping speed", "Standard")();
                }).horizontal()
                    .spacing(16)
                    .accessible_name(aqr::tr("Shipping speed")),
                aqr::row().spacing(8).children({
                    aqr::checkbox(gift).text(aqr::tr("Gift wrap")),
                    aqr::color_picker(wrap_color).accessible_name(aqr::tr("Gift-wrap color")).disabled([=] { return !gift(); }),
                }),
                aqr::label(aqr::tr("Delivery")),
                aqr::row().spacing(8).children({
                    aqr::date_picker(day).accessible_name(aqr::tr("Delivery date")),
                    aqr::time_picker(time).accessible_name(aqr::tr("Delivery time")),
                }),
            });

    const auto ctrl = [](aqr::key value, bool shift = false) { return aqr::shortcut{.key = value, .modifiers = {.shift = shift, .control = true}}; };
    const auto bar = aqr::menu_bar(
        aqr::menu_bar_item(
            aqr::tr("Order"),
            aqr::menu_item(aqr::tr("Add one")).shortcut(ctrl(aqr::key::up)).on_click([=] { quantity.set(quantity() + 1); }),
            aqr::menu_item(aqr::tr("Clear")).shortcut(ctrl(aqr::key::del)).on_click([=] { quantity.set(0); }),
            aqr::menu_separator(),
            aqr::menu_radio(aqr::trc("shipping speed", "Standard"), shipping, speed::standard),
            aqr::menu_radio(aqr::tr("Express"), shipping, speed::express).shortcut(ctrl(aqr::key::e)),
            aqr::menu_check(aqr::tr("Gift wrap"), gift).shortcut(ctrl(aqr::key::g, true))
        ),
        aqr::menu_bar_item(
            aqr::tr("Language"),
            aqr::menu_radio(std::string(settings(language::english).native_name), current, language::english)
                .accessible_locale(std::string(settings(language::english).tag))
                .shortcut({.key = aqr::key::digit_1, .modifiers = {.alt = true}}),
            aqr::menu_radio(std::string(settings(language::french).native_name), current, language::french)
                .accessible_locale(std::string(settings(language::french).tag))
                .shortcut({.key = aqr::key::digit_2, .modifiers = {.alt = true}}),
            aqr::menu_radio(std::string(settings(language::german).native_name), current, language::german)
                .accessible_locale(std::string(settings(language::german).tag))
                .shortcut({.key = aqr::key::digit_3, .modifiers = {.alt = true}})
        )
    );

    const auto content =
        aqr::column()
            .spacing(12)
            .children({
                aqr::row().spacing(8).children({
                    language_label,
                    aqr::select(current, std::vector{language::english, language::french, language::german}, [](const language& value) {
                        return std::string(settings(value).native_name);
                    }).labelled_by(language_label)
                        .option_locale([](language value) { return std::string(settings(value).tag); }),
                }),
                aqr::label(aqr::tr("Every text below follows the chosen language, and the fields follow its conventions for dates, times and numbers.")).wrap(),
                aqr::group_box(aqr::tr("Order"), order),
                aqr::label(summarize).wrap().accessible_announcement(announcement),
            });

    const auto shown =

        aqr::window(content)
            .menu_bar(bar)
            .title(aqr::tr("Localization"))
            .size(aqr::size{560, 600});
    return aqr::run(shown);
}
