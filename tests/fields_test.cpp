#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
import aqr.i18n;
import aqr.platform;
import aqr.gfx;
#include "widgets_helpers.hpp"

struct fixture {
    std::optional<scoped_locale> locale;
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;

    explicit fixture(aqr::element content, aqr::locale conventions = aqr::default_locale())
        : locale(std::in_place, std::move(conventions)), shown(aqr::window(std::move(content)).padding(aqr::insets{})) { paint(); }

    explicit fixture(aqr::window window) : shown(std::move(window)) { paint(); }

    aqr::canvas paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
        return frame;
    }

    bool key(aqr::key value, aqr::key_modifiers modifiers = {}) {
        const bool used = aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = value, .modifiers = modifiers, .text = {}});
        aqr::flush_updates();
        return used;
    }

    bool type(std::string text) {
        const bool used = aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::unknown, .modifiers = {}, .text = std::move(text)});
        aqr::flush_updates();
        return used;
    }

    void click(aqr::point position) {
        mouse.dispatch(shown.root(), {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::left});
        mouse.dispatch(shown.root(), {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::left});
    }
};

aqr::point fields_center(const aqr::element& value) {
    const auto bounds = node_of(value)->bounds();
    return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
}

std::ptrdiff_t fills(const aqr::canvas& frame, aqr::color fill) {
    return std::ranges::count_if(frame.instances(), [&](const auto& shape) {
        return shape.shape[2] == aqr::detail::kind_rounded_rect && shape.shape[1] == 0 && shape.color == std::array{fill.r, fill.g, fill.b, fill.a};
    });
}

struct option_popup {
    aqr::element content;
    aqr::detail::option_list_node* list;
    aqr::detail::mouse_dispatcher mouse;

    explicit option_popup(const aqr::element& field)
        : content(node_of(field)->popup()->content), list(content.widget_node_as<aqr::detail::option_list_node>()) {
        aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
        aqr::flush_updates();
        layout();
    }

    ~option_popup() { aqr::detail::element_access::unmount(content); }
    option_popup(const option_popup&) = delete;
    option_popup& operator=(const option_popup&) = delete;

    aqr::size layout() {
        const auto size = content.measure(1);
        content.arrange({0, 0, size.width, size.height});
        return size;
    }

    bool key(aqr::key value, std::string text = {}) {
        const bool used = aqr::detail::dispatch_key(content, {.type = aqr::key_event_type::press, .key = value, .modifiers = {}, .text = std::move(text)});
        aqr::flush_updates();
        return used;
    }

    bool type(std::string text) { return key(aqr::key::unknown, std::move(text)); }

    aqr::point row(std::size_t index) const {
        const auto bounds = node_of(content)->bounds();
        const auto& style = aqr::option_list_style{};
        const float height = (bounds.height - style.padding.top - style.padding.bottom) /
                             static_cast<float>(std::min<std::size_t>(rows, style.visible_options));
        return {bounds.x + bounds.width / 2, bounds.y + style.padding.top + height * (static_cast<float>(index) + 0.5f)};
    }

    std::size_t rows = 3;
};

const std::vector<std::string> color_names = {"Red", "Green", "Blue"};

TEST_CASE("fields.select_text") {
    aqr::signal value = std::string("Green");
    const auto field = aqr::select(value, color_names).placeholder("Pick a color");
    fixture app{aqr::column(field)};
    CHECK(field.describe() == R"(select("Green"))");
    value.set("Purple");
    aqr::flush_updates();
    CHECK(field.describe() == R"(select("Pick a color"))");
    const auto& picker = *field.widget_node_as<aqr::detail::picker_node>();
    CHECK(picker.placeholder_shown());

    struct size_choice {
        int pixels;
        bool operator==(const size_choice&) const = default;
    };
    const auto sizes = aqr::select(size_choice{12}, std::vector{size_choice{10}, size_choice{12}}, [](const size_choice& choice) {
        return std::format("{} px", choice.pixels);
    });
    fixture other{aqr::column(sizes)};
    CHECK(sizes.describe() == R"(select("12 px"))");
}

TEST_CASE("fields.select_opens") {
    const auto field = aqr::select(std::string("Red"), color_names);
    fixture app{aqr::column(field)};
    CHECK(!field.is_open());
    CHECK(aqr::detail::open_popups(app.shown.content()).empty());
    app.click(fields_center(field));
    CHECK(field.is_open());
    CHECK(aqr::detail::open_popups(app.shown.content()).front().owner == node_of(field));
    app.click(fields_center(field));
    CHECK(!field.is_open());

    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::down));
    CHECK(field.is_open());
    field.set_open(false);
    CHECK(app.key(aqr::key::space));
    CHECK(field.is_open());
    field.set_open(false);
    CHECK(!app.key(aqr::key::a));
    CHECK(!field.is_open());
}

TEST_CASE("fields.select_keyboard_choice") {
    aqr::signal value = std::string("Green");
    std::vector<std::string> changes;
    const auto field = aqr::select(value, color_names).on_change([&](const std::string& next) { changes.push_back(next); });
    fixture app{aqr::column(field)};
    field.set_open(true);
    option_popup popup{field};
    CHECK(popup.list->highlighted() == 1u);
    CHECK(popup.list->describe() == "options(3)");
    CHECK(popup.key(aqr::key::down));
    CHECK(popup.list->highlighted() == 2u);
    popup.key(aqr::key::down);
    CHECK(popup.list->highlighted() == 2u);
    popup.key(aqr::key::home);
    CHECK(popup.list->highlighted() == 0u);
    popup.key(aqr::key::end);
    CHECK(popup.list->highlighted() == 2u);
    CHECK(popup.key(aqr::key::enter));
    CHECK(value() == "Blue");
    CHECK(changes == std::vector<std::string>{"Blue"});
    CHECK(!field.is_open());
    CHECK(field.describe() == R"(select("Blue"))");
    CHECK(!popup.key(aqr::key::escape));
}

TEST_CASE("fields.select_typeahead") {
    const std::vector<std::string> names = {"Apple", "Banana", "Blueberry", "Cherry"};
    aqr::signal value = std::string("Apple");
    const auto field = aqr::select(value, names);
    fixture app{aqr::column(field)};
    option_popup popup{field};
    popup.rows = names.size();
    CHECK(popup.type("b"));
    CHECK(popup.list->highlighted() == 1u);
    popup.type("b");
    CHECK(popup.list->highlighted() == 2u);
    popup.type("b");
    CHECK(popup.list->highlighted() == 1u);
    popup.key(aqr::key::home);
    popup.type("b");
    popup.type("L");
    CHECK(popup.list->highlighted() == 2u);
    CHECK(popup.key(aqr::key::space, " "));
    CHECK(value() == "Apple");
    popup.key(aqr::key::home);
    popup.type("z");
    CHECK(popup.list->highlighted() == 0u);
}

TEST_CASE("fields.select_mouse_choice") {
    aqr::signal value = std::string("Red");
    const auto field = aqr::select(value, color_names);
    fixture app{aqr::column(field)};
    field.set_open(true);
    option_popup popup{field};
    CHECK(node_of(popup.content)->bounds().width >= node_of(field)->bounds().width);
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::move, .position = popup.row(2)});
    CHECK(popup.list->highlighted() == 2u);
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::press, .position = popup.row(1), .button = aqr::mouse_button::left});
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::release, .position = popup.row(1), .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(value() == "Green");
    CHECK(!field.is_open());
}

TEST_CASE("fields.select_scrolls") {
    std::vector<int> numbers(20);
    std::iota(numbers.begin(), numbers.end(), 1);
    aqr::signal value = 1;
    const auto field = aqr::select(value, numbers);
    fixture app{aqr::column(field)};
    option_popup popup{field};
    popup.rows = numbers.size();
    const aqr::option_list_style style;
    CHECK(popup.list->scroll_offset() == 0);
    popup.key(aqr::key::end);
    CHECK(popup.list->highlighted() == 19u);
    CHECK(popup.list->scroll_offset() > 0);
    popup.key(aqr::key::home);
    CHECK(popup.list->scroll_offset() == 0);
    popup.key(aqr::key::page_down);
    CHECK(popup.list->highlighted() == style.visible_options);
    popup.key(aqr::key::home);
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::scroll, .position = popup.row(0), .scroll = {0, 30}});
    CHECK(popup.list->scroll_offset() == 30);
    CHECK(popup.list->highlighted() == 0u);

    value.set(15);
    aqr::flush_updates();
    aqr::detail::element_access::unmount(popup.content);
    aqr::detail::element_access::mount(popup.content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    popup.layout();
    CHECK(popup.list->highlighted() == 14u);
    CHECK(popup.list->scroll_offset() > 0);
}

TEST_CASE("fields.select_options_change") {
    aqr::signal options = color_names;
    aqr::signal value = std::string("Blue");
    const auto field = aqr::select(value, [=] { return options(); }).placeholder("None");
    fixture app{aqr::column(field)};
    option_popup popup{field};
    CHECK(popup.list->highlighted() == 2u);
    options.set({"Red", "Green"});
    aqr::flush_updates();
    CHECK(popup.list->describe() == "options(2)");
    CHECK(popup.list->highlighted() == 0u);
    CHECK(field.describe() == R"(select("None"))");
    CHECK_ABORTS(field.choose(5));
}

TEST_CASE("fields.multi_select") {
    aqr::signal values = std::vector<std::string>{"Blue"};
    std::vector<std::vector<std::string>> changes;
    const auto summary = [](const std::vector<std::string>& chosen) {
        return chosen.empty() ? std::string("None") : std::format("{} chosen", chosen.size());
    };
    const auto field = aqr::multi_select(values, color_names, summary).on_change([&](const auto& next) { changes.push_back(next); });
    fixture app{aqr::column(field)};
    CHECK(field.describe() == R"(multi_select("1 chosen"))");
    field.set_open(true);
    option_popup popup{field};
    CHECK(popup.list->highlighted() == 2u);
    popup.key(aqr::key::home);
    popup.key(aqr::key::enter);
    CHECK((values() == std::vector<std::string>{"Red", "Blue"}));
    CHECK(field.is_open());
    popup.key(aqr::key::end);
    popup.key(aqr::key::space);
    CHECK(values() == std::vector<std::string>{"Red"});
    CHECK(changes.size() == 2);
    aqr::flush_updates();
    CHECK(field.describe() == R"(multi_select("1 chosen"))");
    field.toggle(0);
    aqr::flush_updates();
    CHECK(field.describe() == R"(multi_select("None"))");

    values.set({"Pink"});
    field.toggle(1);
    CHECK((values() == std::vector<std::string>{"Pink", "Green"}));

    CHECK_ABORTS(aqr::multi_select(std::vector<int>{}, std::vector<int>{1}, {}));
}

TEST_CASE("fields.multi_select_marks") {
    aqr::signal values = std::vector<int>{2};
    const auto field = aqr::multi_select(values, std::vector{1, 2, 3}, [](const std::vector<int>&) { return std::string("Numbers"); });
    fixture app{aqr::column(field)};
    option_popup popup{field};
    const auto marks = [&] {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        popup.content.paint(frame);
        const aqr::color check = *aqr::resolve_style(aqr::option_list_style{}, aqr::default_theme()).check;
        return std::ranges::count_if(frame.instances(), [&](const auto& instance) {
            return instance.color[0] == check.r && instance.color[1] == check.g && instance.color[2] == check.b;
        });
    };
    CHECK(marks() == 2);
    values.set({1, 2, 3});
    aqr::flush_updates();
    CHECK(marks() == 6);
}

using namespace std::chrono_literals;

struct calendar_popup {
    aqr::element content;
    aqr::detail::calendar_node* calendar;
    aqr::detail::mouse_dispatcher mouse;

    explicit calendar_popup(const aqr::element& field)
        : content(node_of(field)->popup()->content), calendar(content.widget_node_as<aqr::detail::calendar_node>()) {
        aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
        aqr::flush_updates();
        const auto size = content.measure(1);
        content.arrange({0, 0, size.width, size.height});
    }

    ~calendar_popup() { aqr::detail::element_access::unmount(content); }
    calendar_popup(const calendar_popup&) = delete;
    calendar_popup& operator=(const calendar_popup&) = delete;

    bool key(aqr::key value, aqr::key_modifiers modifiers = {}) {
        const bool used = aqr::detail::dispatch_key(content, {.type = aqr::key_event_type::press, .key = value, .modifiers = modifiers, .text = {}});
        aqr::flush_updates();
        return used;
    }

    void click(aqr::rect area) {
        const aqr::point position{area.x + area.width / 2, area.y + area.height / 2};
        mouse.dispatch(content, {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::left});
        mouse.dispatch(content, {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::left});
        aqr::flush_updates();
    }

    std::size_t index_of(std::chrono::year_month_day day) const {
        return static_cast<std::size_t>(std::ranges::find(calendar->days(), day) - calendar->days().begin());
    }
};

TEST_CASE("fields.date_months") {
    CHECK(aqr::detail::add_months(2026y / std::chrono::January / 31d, std::chrono::months{1}) == 2026y / std::chrono::February / 28d);
    CHECK(aqr::detail::add_months(2024y / std::chrono::March / 31d, std::chrono::months{-1}) == 2024y / std::chrono::February / 29d);
    CHECK(aqr::detail::add_months(2026y / std::chrono::December / 15d, std::chrono::months{1}) == 2027y / std::chrono::January / 15d);
    CHECK(aqr::detail::add_days(2026y / std::chrono::December / 31d, 1) == 2027y / std::chrono::January / 1d);
}

TEST_CASE("fields.date_picker_text") {
    aqr::signal value = 2026y / std::chrono::November / 3d;
    const auto field = aqr::date_picker(value);
    fixture app{aqr::column(field)};
    CHECK(field.describe() == R"(date_picker("2026-11-03"))");
    field.format("%d/%m/%Y");
    aqr::flush_updates();
    CHECK(field.describe() == R"(date_picker("03/11/2026"))");
    value.set(2026y / std::chrono::December / 25d);
    aqr::flush_updates();
    CHECK(field.text() == "25/12/2026");
    CHECK_ABORTS(field.format("%Q"));
    CHECK_ABORTS(field.format("%F%"));
    aqr::signal pattern = std::string("%d.%m.%Y");
    field.format(pattern);
    aqr::flush_updates();
    CHECK(field.text() == "25.12.2026");
    pattern.set("%m/%d/%Y");
    aqr::flush_updates();
    CHECK(field.text() == "12/25/2026");
    pattern.set("");
    aqr::flush_updates();
    CHECK(field.text() == "2026-12-25");
    CHECK_ABORTS({ pattern.set("%Q");
        aqr::flush_updates(); });
    CHECK_ABORTS({ const auto invalid = aqr::date_picker(2026y / std::chrono::February / 30d);
        fixture broken{aqr::column(invalid)}; });
    CHECK(aqr::detail::parse_date(" 2026-11-03 ", "%F") == 2026y / std::chrono::November / 3d);
    CHECK(!aqr::detail::parse_date("2026-11-03x", "%F"));
    CHECK(!aqr::detail::parse_date("2026-02-30", "%F"));
    CHECK(!aqr::detail::parse_date("", "%F"));
}

TEST_CASE("fields.parse_date") {
    using aqr::detail::parse_date;
    const auto november_third = 2026y / std::chrono::November / 3d;

    // Fields, widths and literals.
    CHECK(parse_date("2026-1-3", "%F") == 2026y / std::chrono::January / 3d);
    CHECK(parse_date("20261103", "%Y%m%d") == november_third);
    CHECK(parse_date("2026.11.3", "%Y.%o.%e") == november_third);
    CHECK(parse_date("03%11%2026", "%d%%%m%%%Y") == november_third);
    CHECK(!parse_date("20261-01-01", "%F"));
    CHECK(!parse_date("2026-011-03", "%F"));
    CHECK(!parse_date("03-11-2026", "%d/%m/%Y"));
    CHECK(!parse_date("+2026-11-03", "%F"));
    CHECK(!parse_date("-2026-11-03", "%F"));
    CHECK(!parse_date("2026-11-03", "%Q"));

    // A space in the pattern matches any run of whitespace, including none.
    CHECK(parse_date("\t03   11\n2026 ", "%d %m %Y") == november_third);
    CHECK(parse_date("03112026", "%d %m %Y") == november_third);
    CHECK(!parse_date("03 / 11/2026", "%d/%m/%Y"));

    // Every field is required, and a field read twice must agree.
    CHECK(!parse_date("3 November", "%e %B"));
    CHECK(!parse_date("2026-11", "%Y-%m"));
    CHECK(!parse_date("11 November 2026", "%m %B %Y"));
    CHECK(parse_date("11 3 November 2026", "%m %e %B %Y") == november_third);
    CHECK(!parse_date("12 3 November 2026", "%m %e %B %Y"));
    CHECK(parse_date("2026 2026-11-03", "%Y %F") == november_third);
    CHECK(!parse_date("2025 2026-11-03", "%Y %F"));

    // %b and %B both take full or abbreviated names, ignoring ASCII case.
    CHECK(parse_date("3 november 2026", "%e %B %Y") == november_third);
    CHECK(parse_date("3 NOV 2026", "%e %B %Y") == november_third);
    CHECK(parse_date("November 3, 2026", "%b %e, %Y") == november_third);
    CHECK(!parse_date("3 Novem 2026", "%e %B %Y"));
    CHECK(!parse_date("3 Novembers 2026", "%e %B %Y"));

    aqr::locale french;
    french.month_names.at(1) = "février";
    french.month_names.at(5) = "juin";
    french.month_names.at(6) = "juillet";
    french.abbreviated_month_names.at(1) = "févr.";
    french.abbreviated_month_names.at(5) = "juin";
    french.abbreviated_month_names.at(6) = "juil.";
    french.date_month_names.at(10) = "de novembre";

    // The longest matching name wins, so a shared prefix picks the right month.
    CHECK(parse_date("3 juillet 2026", "%e %B %Y", french) == 2026y / std::chrono::July / 3d);
    CHECK(parse_date("3 juil. 2026", "%e %B %Y", french) == 2026y / std::chrono::July / 3d);
    CHECK(parse_date("3 juin 2026", "%e %b %Y", french) == 2026y / std::chrono::June / 3d);
    CHECK(parse_date("3 de novembre 2026", "%e %B %Y", french) == november_third);
    CHECK(parse_date("3 févr. 2026", "%e %B %Y", french) == 2026y / std::chrono::February / 3d);

    // English names still work in another locale, and case folding covers ASCII letters only.
    CHECK(parse_date("3 July 2026", "%e %B %Y", french) == 2026y / std::chrono::July / 3d);
    CHECK(parse_date("3 JUIN 2026", "%e %B %Y", french) == 2026y / std::chrono::June / 3d);
    CHECK(!parse_date("3 FÉVRIER 2026", "%e %B %Y", french));

    // Dates formatted by a locale parse back with that locale, including its digits and direction marks.
    for (const auto* tag : {"en-US", "fr-FR", "de-DE", "es-ES", "ru-RU", "pl-PL", "ar-EG", "fa-IR", "he-IL", "ja-JP", "zh-CN", "ko-KR", "hi-IN", "th-TH"}) {
        const auto& conventions = aqr::locale_for(tag);

        for (unsigned month = 1; month <= 12; ++month) {
            const auto day = 2026y / std::chrono::month(month) / 28d;

            for (const auto style : {aqr::date_style::short_date, aqr::date_style::long_date}) {
                const auto text = aqr::format_date(day, conventions, style);
                const auto& pattern = style == aqr::date_style::long_date ? conventions.long_date_format : conventions.date_format;
                INFO(tag << " " << text << " " << pattern);
                CHECK(parse_date(text, pattern, conventions) == day);
            }
        }
    }
}

TEST_CASE("fields.date_picker_month_names") {
    aqr::signal value = 2026y / std::chrono::November / 3d;
    aqr::locale conventions;
    conventions.date_format = "%d %B %Y";
    const auto field = aqr::date_picker(value);
    fixture app{aqr::column(field), conventions};
    CHECK(field.text() == "03 November 2026");

    app.key(aqr::key::tab);
    CHECK(app.type("02 December 2026"));
    CHECK(!field.invalid());
    CHECK(app.key(aqr::key::enter));
    CHECK(value() == 2026y / std::chrono::December / 2d);

    field.format("%b %d, %Y %%");
    aqr::flush_updates();
    CHECK(field.text() == "Dec 02, 2026 %");
    app.key(aqr::key::a, {.control = true});
    CHECK(app.type("Feb 29, 2026 %"));
    CHECK(field.invalid());
    app.key(aqr::key::a, {.control = true});
    CHECK(app.type("Feb 28, 2026 %"));
    CHECK(!field.invalid());
    CHECK(app.key(aqr::key::enter));
    CHECK(value() == 2026y / std::chrono::February / 28d);
}

TEST_CASE("fields.date_picker_localized_date_pattern") {
    const auto& french = aqr::locale_for("fr-FR");
    aqr::signal value = 2026y / std::chrono::November / 3d;
    const auto field = aqr::date_picker(value).format(french.long_date_format);
    fixture app{aqr::column(field), french};
    CHECK(field.text() == "3 novembre 2026");

    app.key(aqr::key::tab);
    app.key(aqr::key::a, {.control = true});
    CHECK(app.type("2 f\u00e9vrier 2027"));
    CHECK(!field.invalid());
    CHECK(app.key(aqr::key::enter));
    CHECK(value() == 2027y / std::chrono::February / 2d);
}

TEST_CASE("fields.localized_number_and_date_input") {
    const auto& arabic = aqr::locale_for("ar-EG");
    aqr::signal amount = 1234.5;
    aqr::signal day = 2026y / std::chrono::November / 3d;
    const auto number = aqr::number_input(amount).precision(2).grouping();
    const auto date = aqr::date_picker(day);
    fixture app{aqr::column(number, date), arabic};
    CHECK(number.text() == "١٬٢٣٤٫٥٠");

    app.key(aqr::key::tab);
    app.key(aqr::key::a, {.control = true});
    CHECK(app.type("٢٣٤٫٢٥"));
    CHECK(app.key(aqr::key::enter));
    CHECK(amount() == 234.25);

    app.key(aqr::key::tab);
    app.key(aqr::key::a, {.control = true});
    CHECK(app.type("٠٢/٠٢/٢٠٢٧"));
    CHECK(!date.invalid());
    CHECK(app.key(aqr::key::enter));
    CHECK(day() == 2027y / std::chrono::February / 2d);
}

TEST_CASE("fields.date_picker_typing") {
    aqr::signal value = 2026y / std::chrono::November / 3d;
    std::vector<std::chrono::year_month_day> changes;
    const auto field = aqr::date_picker(value).max(2026y / std::chrono::December / 31d).on_change([&](const auto& day) { changes.push_back(day); });
    fixture app{aqr::column(field, aqr::button("Other"))};
    app.key(aqr::key::tab);
    app.type("2026-12-2");
    CHECK(field.text() == "2026-12-2");
    CHECK(!field.invalid());
    CHECK(app.key(aqr::key::enter));
    CHECK(value() == 2026y / std::chrono::December / 2d);
    CHECK(changes.size() == 1);
    CHECK(field.text() == "2026-12-02");

    app.key(aqr::key::end);
    app.key(aqr::key::backspace);
    CHECK(field.invalid());
    app.type("1x");
    CHECK(field.invalid());

    for (int count = 0; count < 8; ++count) {
        app.key(aqr::key::backspace);
    }

    app.type("7-01-01");
    CHECK(field.text() == "2027-01-01");
    CHECK(field.invalid());
    app.key(aqr::key::enter);
    CHECK(field.text() == "2027-01-01");
    CHECK(value() == 2026y / std::chrono::December / 2d);
    app.key(aqr::key::tab);
    CHECK(field.text() == "2026-12-02");
    CHECK(!field.invalid());
    CHECK(changes.size() == 1);

    app.key(aqr::key::tab, {.shift = true});
    app.key(aqr::key::backspace);
    CHECK(field.invalid());
    app.key(aqr::key::tab);
    CHECK(field.text() == "2026-12-02");

    app.key(aqr::key::tab, {.shift = true});
    app.type("2");
    CHECK(app.key(aqr::key::escape));
    CHECK(field.text() == "2026-12-02");
    CHECK(!app.key(aqr::key::escape));
    CHECK(app.key(aqr::key::down));
    CHECK(field.is_open());
}

TEST_CASE("fields.date_picker_optional") {
    aqr::signal<std::optional<std::chrono::year_month_day>> value{std::nullopt};
    std::vector<std::optional<std::chrono::year_month_day>> changes;
    const auto field = aqr::date_picker(value).placeholder("No date").on_change([&](const auto& day) { changes.push_back(day); });
    fixture app{aqr::column(field, aqr::button("Other"))};
    CHECK(field.text().empty());
    {
        calendar_popup popup{field};
        CHECK(popup.calendar->focused_day() == aqr::detail::today());
    }
    field.choose(2026y / std::chrono::March / 9d);
    CHECK(value() == 2026y / std::chrono::March / 9d);
    aqr::flush_updates();
    CHECK(field.text() == "2026-03-09");
    app.key(aqr::key::tab);
    app.key(aqr::key::backspace);
    CHECK(!field.invalid());
    app.key(aqr::key::tab);
    CHECK(!value());
    CHECK(changes == std::vector<std::optional<std::chrono::year_month_day>>{2026y / std::chrono::March / 9d, std::nullopt});
}

TEST_CASE("fields.date_picker_weeks") {
    const auto day = 2026y / std::chrono::November / 3d;
    const auto monday_first = aqr::date_picker(day);
    fixture app{aqr::column(monday_first)};
    {
        calendar_popup popup{monday_first};
        CHECK(popup.calendar->describe() == "calendar(November 2026)");
        CHECK(popup.calendar->days().front() == 2026y / std::chrono::October / 26d);
        CHECK(popup.calendar->days().back() == 2026y / std::chrono::December / 6d);
    }

    const auto sunday_first = aqr::date_picker(day);
    fixture american{aqr::column(sunday_first), aqr::locale{.first_weekday = std::chrono::Sunday, .hour_cycle = aqr::hour_cycle::h12}};
    {
        calendar_popup popup{sunday_first};
        CHECK(popup.calendar->days().front() == 2026y / std::chrono::November / 1d);
    }

    const auto saturday_first = aqr::date_picker(day).first_weekday(std::chrono::Saturday);
    fixture other{aqr::column(saturday_first), aqr::locale{.first_weekday = std::chrono::Sunday, .hour_cycle = aqr::hour_cycle::h24}};
    calendar_popup popup{saturday_first};
    CHECK(popup.calendar->days().front() == 2026y / std::chrono::October / 31d);
}

TEST_CASE("fields.date_picker_locale_names") {
    const auto day = 2026y / std::chrono::November / 3d;
    aqr::locale french;
    french.month_names.at(10) = "novembre";
    french.weekday_names = {"di", "lu", "ma", "me", "je", "ve", "sa"};
    french.date_format = "%d/%m/%Y";
    const auto field = aqr::date_picker(day);
    fixture app{aqr::column(field)};
    CHECK(field.text() == "2026-11-03");
    {
        calendar_popup popup{field};
        CHECK(popup.calendar->describe() == "calendar(November 2026)");
        CHECK(popup.calendar->weekdays().front() == "Mo");
    }

    aqr::set_locale(french);
    aqr::flush_updates();
    CHECK(field.text() == "03/11/2026");
    {
        calendar_popup popup{field};
        CHECK(popup.calendar->describe() == "calendar(novembre 2026)");
        CHECK(popup.calendar->weekdays().front() == "lu");
        CHECK(popup.calendar->weekdays().back() == "di");
    }

    field.format("%Y.%m.%d")
        .month_title([](const std::chrono::year_month& month) { return std::format("{}/{}", static_cast<unsigned>(month.month()), static_cast<int>(month.year())); })
        .weekday_label([](const std::chrono::weekday& weekday) { return std::to_string(weekday.c_encoding()); });
    aqr::flush_updates();
    CHECK(field.text() == "2026.11.03");
    calendar_popup popup{field};
    CHECK(popup.calendar->describe() == "calendar(11/2026)");
    CHECK(popup.calendar->weekdays().front() == "1");

    aqr::locale broken;
    broken.date_format = "%Q";
    CHECK_ABORTS({ const auto invalid = aqr::date_picker(day);
        fixture shown{aqr::column(invalid), broken}; });
}

TEST_CASE("fields.date_picker_keyboard") {
    aqr::signal value = 2026y / std::chrono::November / 30d;
    std::vector<std::chrono::year_month_day> changes;
    const auto field = aqr::date_picker(value).on_change([&](const auto& day) { changes.push_back(day); });
    fixture app{aqr::column(field)};
    field.set_open(true);
    calendar_popup popup{field};
    CHECK(popup.calendar->focused_day() == 2026y / std::chrono::November / 30d);
    CHECK(popup.key(aqr::key::right));
    CHECK(popup.calendar->focused_day() == 2026y / std::chrono::December / 1d);
    CHECK(popup.calendar->month() == 2026y / std::chrono::December);
    CHECK(popup.calendar->describe() == "calendar(December 2026)");
    popup.key(aqr::key::up);
    CHECK(popup.calendar->focused_day() == 2026y / std::chrono::November / 24d);
    popup.key(aqr::key::down);
    CHECK(popup.calendar->focused_day() == 2026y / std::chrono::December / 1d);
    popup.key(aqr::key::home);
    CHECK(popup.calendar->focused_day() == 2026y / std::chrono::November / 30d);
    popup.key(aqr::key::end);
    CHECK(popup.calendar->focused_day() == 2026y / std::chrono::December / 6d);
    popup.key(aqr::key::page_up);
    CHECK(popup.calendar->focused_day() == 2026y / std::chrono::November / 6d);
    popup.key(aqr::key::page_down, {.shift = true});
    CHECK(popup.calendar->focused_day() == 2027y / std::chrono::November / 6d);
    CHECK(popup.key(aqr::key::enter));
    CHECK(value() == 2027y / std::chrono::November / 6d);
    CHECK(changes == std::vector{2027y / std::chrono::November / 6d});
    CHECK(!field.is_open());
}

TEST_CASE("fields.date_picker_limits") {
    aqr::signal value = 2026y / std::chrono::November / 10d;
    aqr::signal latest = 2026y / std::chrono::November / 20d;
    const auto field =
        aqr::date_picker(value)
            .min(2026y / std::chrono::November / 5d)
            .max([=] { return latest(); })
            .disabled_days([](const std::chrono::year_month_day& day) {
                return std::chrono::weekday{std::chrono::sys_days{day}} == std::chrono::Sunday;
            });
    fixture app{aqr::column(field)};
    field.choose(2026y / std::chrono::November / 4d);
    field.choose(2026y / std::chrono::November / 21d);
    field.choose(2026y / std::chrono::November / 15d);
    CHECK(value() == 2026y / std::chrono::November / 10d);
    field.choose(2026y / std::chrono::November / 20d);
    CHECK(value() == 2026y / std::chrono::November / 20d);

    field.set_open(true);
    calendar_popup popup{field};
    popup.key(aqr::key::right);
    CHECK(popup.key(aqr::key::enter));
    CHECK(value() == 2026y / std::chrono::November / 20d);
    CHECK(field.is_open());
    latest.set(2026y / std::chrono::November / 25d);
    aqr::flush_updates();
    field.choose(2026y / std::chrono::November / 24d);
    CHECK(value() == 2026y / std::chrono::November / 24d);
}

TEST_CASE("fields.disabled_date_picker") {
    aqr::signal value = 2026y / std::chrono::November / 10d;
    const auto field = aqr::date_picker(value).disabled(true);
    fixture app{aqr::column(field)};
    CHECK(field.describe() == R"(date_picker("2026-11-10", disabled))");
    field.choose(2026y / std::chrono::November / 12d);
    field.set_open(true);
    aqr::flush_updates();
    CHECK(value() == 2026y / std::chrono::November / 10d);
    CHECK(!field.is_open());
}

TEST_CASE("fields.date_picker_mouse") {
    aqr::signal value = 2026y / std::chrono::November / 3d;
    const auto field = aqr::date_picker(value);
    fixture app{aqr::column(field)};
    app.click(fields_center(field));
    CHECK(!field.is_open());
    const auto bounds = node_of(field)->bounds();
    app.click({bounds.x + bounds.width - 6, bounds.y + bounds.height / 2});
    CHECK(field.is_open());
    calendar_popup popup{field};
    using button = aqr::detail::calendar_node::month_button;
    const auto hover = [&](aqr::point position) {
        popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::move, .position = position});
        aqr::flush_updates();
    };
    const auto next = popup.calendar->next_button();
    const auto painted = [&](aqr::color fill) {
        aqr::canvas frame(app.atlas, 1);
        popup.content.paint(frame);
        return fills(frame, fill);
    };
    const auto colors = aqr::default_theme().colors;
    const auto highlights = [&] { return painted(colors.control_hover); };
    CHECK(!popup.calendar->hovered_button());
    CHECK(highlights() == 0);
    hover({next.x + next.width / 2, next.y + next.height / 2});
    CHECK(popup.calendar->hovered_button() == button::next);
    CHECK(highlights() == 1);
    const auto previous = popup.calendar->previous_button();
    hover({previous.x + previous.width / 2, previous.y + previous.height / 2});
    CHECK(popup.calendar->hovered_button() == button::previous);
    hover({next.x - 40, next.y + next.height / 2});
    CHECK(!popup.calendar->hovered_button());
    CHECK(highlights() == 0);

    const auto press = [&](aqr::point position) {
        popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::left});
        aqr::flush_updates();
    };
    const auto release = [&](aqr::point position) {
        popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::left});
        aqr::flush_updates();
    };
    const aqr::point next_middle{next.x + next.width / 2, next.y + next.height / 2};
    press(next_middle);
    CHECK(painted(colors.control_pressed) == 1);
    CHECK(highlights() == 0);
    hover({previous.x + previous.width / 2, previous.y + previous.height / 2});
    CHECK(painted(colors.control_pressed) == 0);
    CHECK(highlights() == 1);
    hover(next_middle);
    CHECK(painted(colors.control_pressed) == 1);
    release(next_middle);
    CHECK(painted(colors.control_pressed) == 0);
    CHECK(highlights() == 1);
    CHECK(popup.calendar->month() == 2026y / std::chrono::December);
    popup.click(popup.calendar->previous_button());
    const auto day = popup.calendar->day_area(10);
    const aqr::point day_middle{day.x + day.width / 2, day.y + day.height / 2};
    press(day_middle);
    CHECK(painted(colors.control_pressed) == 1);
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::cancel});
    aqr::flush_updates();
    CHECK(painted(colors.control_pressed) == 0);
    popup.click(popup.calendar->next_button());
    CHECK(popup.calendar->month() == 2026y / std::chrono::December);
    popup.click(popup.calendar->previous_button());
    popup.click(popup.calendar->previous_button());
    CHECK(popup.calendar->month() == 2026y / std::chrono::October);
    const auto target = 2026y / std::chrono::October / 14d;
    popup.click(popup.calendar->day_area(popup.index_of(target)));
    CHECK(value() == target);
    CHECK(!field.is_open());
}

TEST_CASE("fields.time_picker_text") {
    aqr::signal value = std::chrono::minutes{9 * 60 + 5};
    const auto field = aqr::time_picker(value);
    fixture app{aqr::column(field)};
    CHECK(field.describe() == R"(time_picker("09:05"))");
    value.set(std::chrono::minutes{23 * 60 + 59});
    aqr::flush_updates();
    CHECK(field.describe() == R"(time_picker("23:59"))");
    CHECK(!field.segment_bounds(aqr::time_picker::segment::period));

    aqr::signal afternoon = std::chrono::minutes{0};
    const auto twelve = aqr::time_picker(afternoon);
    fixture american{aqr::column(twelve), aqr::locale{.first_weekday = std::chrono::Sunday, .hour_cycle = aqr::hour_cycle::h12}};
    CHECK(twelve.describe() == R"(time_picker("12:00 AM"))");
    afternoon.set(std::chrono::minutes{13 * 60 + 30});
    aqr::flush_updates();
    CHECK(twelve.describe() == R"(time_picker("1:30 PM"))");
    CHECK(twelve.segment_bounds(aqr::time_picker::segment::period).has_value());
    twelve.hour_cycle(aqr::hour_cycle::h24);
    aqr::flush_updates();
    CHECK(twelve.describe() == R"(time_picker("13:30"))");

    aqr::locale greek{.hour_cycle = aqr::hour_cycle::h12};
    greek.am = "\u03c0.\u03bc.";
    greek.pm = "\u03bc.\u03bc.";
    const auto localized = aqr::time_picker(std::chrono::minutes{13 * 60});
    fixture athens{aqr::column(localized), greek};
    CHECK(localized.describe() == "time_picker(\"1:00 \u03bc.\u03bc.\")");
    aqr::signal morning = std::string("vorm.");
    localized.period_names(morning, "nachm.");
    aqr::flush_updates();
    CHECK(localized.describe() == R"(time_picker("1:00 nachm."))");

    const auto following = aqr::time_picker(std::chrono::minutes{13 * 60});
    fixture switching{aqr::column(following)};
    CHECK(following.describe() == R"(time_picker("13:00"))");
    aqr::set_locale(aqr::locale{.hour_cycle = aqr::hour_cycle::h12});
    aqr::flush_updates();
    CHECK(following.describe() == R"(time_picker("1:00 PM"))");

    CHECK_ABORTS({ const auto invalid = aqr::time_picker(std::chrono::minutes{24 * 60});
        fixture broken{aqr::column(invalid)}; });
}

TEST_CASE("fields.time_picker_keys") {
    aqr::signal value = std::chrono::minutes{9 * 60 + 30};
    std::vector<std::chrono::minutes> changes;
    const auto field = aqr::time_picker(value).on_change([&](std::chrono::minutes next) { changes.push_back(next); });
    fixture app{aqr::column(field)};
    app.key(aqr::key::tab);
    CHECK(field.active_segment() == aqr::time_picker::segment::hours);
    CHECK(app.key(aqr::key::up));
    CHECK(value() == std::chrono::minutes{10 * 60 + 30});
    app.key(aqr::key::right);
    CHECK(field.active_segment() == aqr::time_picker::segment::minutes);

    for (int count = 0; count < 30; ++count) {
        app.key(aqr::key::up);
    }

    CHECK(value() == std::chrono::minutes{10 * 60});
    app.key(aqr::key::down);
    CHECK(value() == std::chrono::minutes{10 * 60 + 59});
    CHECK(!app.key(aqr::key::right));
    app.key(aqr::key::left);

    for (int count = 0; count < 11; ++count) {
        app.key(aqr::key::down);
    }

    CHECK(value() == std::chrono::minutes{23 * 60 + 59});
    CHECK(changes.size() == 43);
    CHECK(!app.key(aqr::key::left));
}

TEST_CASE("fields.time_picker_typing") {
    aqr::signal value = std::chrono::minutes{0};
    const auto field = aqr::time_picker(value);
    fixture app{aqr::column(field)};
    app.key(aqr::key::tab);
    app.type("1");
    CHECK(value() == std::chrono::hours{1});
    CHECK(field.active_segment() == aqr::time_picker::segment::hours);
    app.type("7");
    CHECK(value() == std::chrono::hours{17});
    CHECK(field.active_segment() == aqr::time_picker::segment::minutes);
    app.type("8");
    CHECK(value() == std::chrono::minutes{17 * 60 + 8});
    app.key(aqr::key::left);
    app.type("2");
    app.type("9");
    CHECK(value() == std::chrono::minutes{9 * 60 + 8});
    app.type("4");
    app.type("5");
    CHECK(value() == std::chrono::minutes{9 * 60 + 45});
    CHECK(!app.type("x"));
}

TEST_CASE("fields.time_picker_twelve_hours") {
    aqr::signal value = std::chrono::minutes{9 * 60};
    const auto field = aqr::time_picker(value).hour_cycle(aqr::hour_cycle::h12);
    fixture app{aqr::column(field)};
    app.key(aqr::key::tab);
    app.type("1");
    app.type("2");
    CHECK(value() == std::chrono::minutes{0});
    app.key(aqr::key::right);
    app.key(aqr::key::right);
    CHECK(field.active_segment() == aqr::time_picker::segment::period);
    app.type("p");
    CHECK(value() == std::chrono::hours{12});
    CHECK(field.describe() == R"(time_picker("12:00 PM"))");
    app.key(aqr::key::up);
    CHECK(value() == std::chrono::minutes{0});
    app.type("P");
    app.key(aqr::key::left);
    app.key(aqr::key::left);
    app.type("3");
    CHECK(value() == std::chrono::hours{15});
    field.hour_cycle(aqr::hour_cycle::h24);
    aqr::flush_updates();
    CHECK(field.active_segment() != aqr::time_picker::segment::period);

    aqr::locale greek{.hour_cycle = aqr::hour_cycle::h12};
    greek.am = "\u03c0.\u03bc.";
    greek.pm = "\u03bc.\u03bc.";
    aqr::signal time = std::chrono::minutes{9 * 60};
    const auto localized = aqr::time_picker(time);
    fixture athens{aqr::column(localized), greek};
    athens.key(aqr::key::tab);
    athens.key(aqr::key::right);
    athens.key(aqr::key::right);
    CHECK(athens.type("\u03bc"));
    CHECK(time() == std::chrono::hours{21});
    CHECK(!athens.type("p"));
    CHECK(athens.type("\u03c0"));
    CHECK(time() == std::chrono::hours{9});
    localized.period_names("a.m.", "after");
    aqr::flush_updates();
    CHECK(!athens.type("a"));
}

TEST_CASE("fields.time_picker_mouse") {
    const auto field = aqr::time_picker(std::chrono::minutes{0}).hour_cycle(aqr::hour_cycle::h12);
    fixture app{aqr::column(field)};
    const auto minutes = *field.segment_bounds(aqr::time_picker::segment::minutes);
    app.click({minutes.x + minutes.width / 2, minutes.y + minutes.height / 2});
    CHECK(node_of(field)->has_focus());
    CHECK(field.active_segment() == aqr::time_picker::segment::minutes);
    const auto period = *field.segment_bounds(aqr::time_picker::segment::period);
    CHECK(period.x > minutes.x + minutes.width);
    app.click({period.x + period.width / 2, period.y + period.height / 2});
    CHECK(field.active_segment() == aqr::time_picker::segment::period);
}

struct menu_popup {
    aqr::element content;
    aqr::detail::mouse_dispatcher mouse;
    std::shared_ptr<int> closes = std::make_shared<int>(0);

    explicit menu_popup(aqr::element menu, const aqr::element& owner = {}) : content(std::move(menu)) {
        if (const auto opener = node_of(owner)) {
            aqr::detail::element_access::mount(content, aqr::detail::inherited_from(*opener));
        } else {
            aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
        }

        aqr::detail::element_access::updates(content)->close_popups = [closes = closes] { ++*closes; };
        aqr::detail::focus_first(content);
        aqr::flush_updates();
        const auto size = content.measure(1);
        content.arrange({0, 0, size.width, size.height});
    }

    ~menu_popup() { aqr::detail::element_access::unmount(content); }
    menu_popup(const menu_popup&) = delete;
    menu_popup& operator=(const menu_popup&) = delete;

    bool key(aqr::key value) {
        const bool used = aqr::detail::dispatch_key(content, {.type = aqr::key_event_type::press, .key = value, .modifiers = {}, .text = {}});
        aqr::flush_updates();
        return used;
    }

    void move(const aqr::element& target) {
        mouse.dispatch(content, {.type = aqr::mouse_event_type::move, .position = fields_center(target)});
        aqr::flush_updates();
    }

    void click(const aqr::element& target) {
        mouse.dispatch(content, {.type = aqr::mouse_event_type::press, .position = fields_center(target), .button = aqr::mouse_button::left});
        mouse.dispatch(content, {.type = aqr::mouse_event_type::release, .position = fields_center(target), .button = aqr::mouse_button::left});
        aqr::flush_updates();
    }

    std::shared_ptr<aqr::detail::node> focused() const { return aqr::detail::element_access::updates(content)->focused.lock(); }
};

TEST_CASE("fields.number_text") {
    using aqr::detail::format_number;
    using aqr::detail::parse_number;
    CHECK(format_number(-42, std::nullopt, ".") == "-42");
    CHECK(format_number(0.1 + 0.2, std::nullopt, ",") == "0,30000000000000004");
    CHECK(format_number(2.5, 2, ",") == "2,50");
    CHECK(format_number(-0.0, std::nullopt, ".") == "0");
    CHECK(format_number(1e21, std::nullopt, ".") == "1000000000000000000000");

    CHECK(parse_number<int>("-12", ".") == -12);
    CHECK(parse_number<double>("1,5", ",") == 1.5);
    CHECK(parse_number<double>("1,", ",") == 1.0);
    CHECK(parse_number<double>(",5", ",") == 0.5);
    CHECK(!parse_number<double>("1.5", ","));
    CHECK(!parse_number<int>("1.5", "."));

    for (const auto* text : {"", "-", ".", "-.", "1e5", "+1", " 1", "1-"}) {
        CHECK(!parse_number<double>(text, "."));
    }

    CHECK(parse_number<int>("99999999999", ".") == std::numeric_limits<int>::max());
    CHECK(parse_number<int>("-99999999999", ".") == std::numeric_limits<int>::lowest());
    CHECK(parse_number<float>("0." + std::string(60, '0') + "1", ".") == 0.0f);
    CHECK(parse_number<float>(std::string(60, '9'), ".") == std::numeric_limits<float>::max());

    using aqr::detail::partial_number;
    CHECK(partial_number("", ".", false, std::nullopt));
    CHECK(partial_number("-", ".", true, std::nullopt));
    CHECK(!partial_number("-", ".", false, std::nullopt));
    CHECK(partial_number("12.", ".", false, std::nullopt));
    CHECK(!partial_number("1.2.", ".", false, std::nullopt));
    CHECK(!partial_number("1.2", ".", false, 0));
    CHECK(partial_number("1.25", ".", false, 2));
    CHECK(!partial_number("1.255", ".", false, 2));
    CHECK(!partial_number("1a", ".", false, std::nullopt));
}

TEST_CASE("fields.number_input_typing") {
    aqr::signal value = 5;
    std::vector<int> changes;
    const auto field = aqr::number_input(value).min(0).max(100).on_change([&](int number) { changes.push_back(number); });
    fixture app{aqr::column(field, aqr::button("Other"))};
    CHECK(field.describe() == R"(number_input("5"))");
    app.key(aqr::key::tab);
    app.type("4");
    app.type("x");
    app.type("-");
    app.type("2");
    CHECK(field.text() == "42");
    CHECK(app.key(aqr::key::enter));
    CHECK(value() == 42);
    app.type("0");
    CHECK(app.key(aqr::key::enter));
    CHECK(value() == 100);
    CHECK(field.text() == "100");
    app.key(aqr::key::backspace);
    app.key(aqr::key::backspace);
    app.key(aqr::key::backspace);
    app.type("007");
    CHECK(!field.invalid());
    app.key(aqr::key::tab);
    CHECK(value() == 7);
    CHECK(field.text() == "7");
    CHECK(changes == std::vector<int>{42, 100, 7});

    app.key(aqr::key::tab, {.shift = true});
    app.key(aqr::key::backspace);
    CHECK(field.invalid());
    app.key(aqr::key::enter);
    CHECK(field.invalid());
    CHECK(field.text().empty());
    app.key(aqr::key::tab);
    CHECK(!field.invalid());
    CHECK(field.text() == "7");
    app.key(aqr::key::tab, {.shift = true});
    app.type("9");
    CHECK(app.key(aqr::key::escape));
    CHECK(field.text() == "7");
    CHECK(!app.key(aqr::key::escape));
    CHECK(value() == 7);
    CHECK(changes.size() == 3);
}

TEST_CASE("fields.number_input_steps") {
    aqr::signal value = 7;
    const auto field = aqr::number_input(value).min(-10).max(20).step(5);
    fixture app{aqr::column(field)};
    field.step_by(1);
    aqr::flush_updates();
    CHECK(value() == 10);
    CHECK(field.text() == "10");
    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::up));
    CHECK(value() == 15);
    CHECK(app.key(aqr::key::page_up));
    CHECK(value() == 20);
    CHECK(app.key(aqr::key::page_down));
    CHECK(value() == -10);
    app.key(aqr::key::a, {.control = true});
    app.type("-");
    CHECK(field.invalid());
    app.type("3");
    CHECK(app.key(aqr::key::down));
    CHECK(value() == -5);
    CHECK(field.text() == "-5");
    CHECK(app.key(aqr::key::home));
    CHECK(value() == -5);

    aqr::signal amount = 0.0;
    const auto decimal = aqr::number_input(amount).step(0.1);
    fixture other{aqr::column(decimal)};

    for (int count = 0; count < 3; ++count) {
        decimal.step_by(1);
    }

    aqr::flush_updates();
    CHECK(amount() == 0.3);
    CHECK(decimal.text() == "0.3");
    amount.set(0.25);
    decimal.step_by(-1);
    CHECK(amount() == 0.2);
}

TEST_CASE("fields.number_input_decimals") {
    aqr::signal value = 2.5;
    const auto field = aqr::number_input(value).precision(2);
    fixture app{aqr::column(field, aqr::button("Other")), aqr::locale{.decimal_separator = ","}};
    CHECK(field.text() == "2,50");
    app.key(aqr::key::tab);
    app.type("1.");
    app.type("1,");
    app.type("2");
    app.type("5");
    app.type("9");
    CHECK(field.text() == "1,25");
    app.key(aqr::key::enter);
    CHECK(value() == 1.25);

    aqr::signal<std::string> separator = std::string("'");
    const auto custom = aqr::number_input(0.5).decimal_separator(separator);
    fixture swiss{aqr::column(custom)};
    CHECK(custom.text() == "0'5");
    separator.set(".");
    aqr::flush_updates();
    CHECK(custom.text() == "0.5");

    aqr::signal whole = 3;
    const auto integer = aqr::number_input(whole);
    fixture third{aqr::column(integer)};
    third.key(aqr::key::tab);
    third.type("3.");
    CHECK(integer.text() == "3");
}

TEST_CASE("fields.number_input_mouse") {
    aqr::signal value = 5;
    const auto field = aqr::number_input(value).max(9).step_buttons();
    fixture app{aqr::column(field, aqr::button("Other"))};
    const auto bounds = node_of(field)->bounds();
    const auto padding = aqr::control_metrics{}.field_padding;
    const float button = bounds.height - padding.top - padding.bottom;
    const float middle = bounds.y + bounds.height / 2;
    const aqr::point up{bounds.x + bounds.width - padding.end - button / 2, middle};
    const aqr::point down{bounds.x + bounds.width - padding.end - button * 3 / 2, middle};
    const auto colors = aqr::default_theme().colors;
    const auto hovered = fills(app.paint(), colors.control);
    const auto pressed = fills(app.paint(), colors.control_pressed);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::move, .position = up});
    CHECK(fills(app.paint(), colors.control) == hovered + 1);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::press, .position = up, .button = aqr::mouse_button::left});
    CHECK(fills(app.paint(), colors.control) == hovered);
    CHECK(fills(app.paint(), colors.control_pressed) == pressed + 1);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::release, .position = up, .button = aqr::mouse_button::left});
    CHECK(fills(app.paint(), colors.control) == hovered + 1);
    CHECK(fills(app.paint(), colors.control_pressed) == pressed);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::move, .position = fields_center(field)});
    CHECK(fills(app.paint(), colors.control) == hovered);
    CHECK(value() == 6);
    app.click(down);
    app.click(down);
    CHECK(value() == 4);
    CHECK(aqr::detail::dispatch_key(app.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::up, .modifiers = {}, .text = {}}));
    aqr::flush_updates();
    CHECK(value() == 5);

    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::press, .position = up, .button = aqr::mouse_button::left});
    CHECK(value() == 6);
    const auto start = aqr::detail::timer_clock::now();
    aqr::detail::run_timers(start + std::chrono::milliseconds(400));
    CHECK(value() == 7);
    aqr::detail::run_timers(start + std::chrono::milliseconds(450));
    aqr::detail::run_timers(start + std::chrono::milliseconds(500));
    aqr::detail::run_timers(start + std::chrono::milliseconds(550));
    CHECK(value() == 9);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::release, .position = up, .button = aqr::mouse_button::left});
    value.set(5);
    aqr::flush_updates();
    aqr::detail::run_timers(start + std::chrono::milliseconds(1000));
    CHECK(value() == 5);

    const auto scroll = [&](float distance) {
        app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::scroll, .position = fields_center(field), .scroll = {0, distance}});
        aqr::flush_updates();
    };
    scroll(-15);
    CHECK(value() == 6);
    scroll(4);
    scroll(4);
    CHECK(value() == 6);
    scroll(4);
    CHECK(value() == 5);
    scroll(-100);
    CHECK(value() == 6);
    app.key(aqr::key::tab);
    scroll(-15);
    CHECK(value() == 6);
}

std::ptrdiff_t strokes(const aqr::canvas& frame, aqr::color stroke) {
    return std::ranges::count_if(frame.instances(), [&](const auto& shape) {
        return shape.shape[2] == aqr::detail::kind_segment && shape.color == std::array{stroke.r, stroke.g, stroke.b, stroke.a};
    });
}

TEST_CASE("fields.number_input_step_limits") {
    aqr::signal value = 8;
    aqr::signal high = 9;
    const aqr::color grey = aqr::rgb(0x123456);
    const auto field = aqr::number_input(value).min(0).max(high).step_buttons().style(aqr::field_style{.disabled = grey});
    fixture app{aqr::column(field, aqr::button("Other"))};
    const auto bounds = node_of(field)->bounds();
    const auto padding = aqr::control_metrics{}.field_padding;
    const float button = bounds.height - padding.top - padding.bottom;
    const float middle = bounds.y + bounds.height / 2;
    const aqr::point up{bounds.x + bounds.width - padding.end - button / 2, middle};
    const aqr::point down{bounds.x + bounds.width - padding.end - button * 3 / 2, middle};
    const auto colors = aqr::default_theme().colors;
    CHECK(strokes(app.paint(), grey) == 0);

    app.click(up);
    aqr::flush_updates();
    CHECK(value() == 9);
    CHECK(strokes(app.paint(), grey) == 2);
    const auto pressed = fills(app.paint(), colors.control_pressed);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::press, .position = up, .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(fills(app.paint(), colors.control_pressed) == pressed);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::release, .position = up, .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(value() == 9);

    high.set(10);
    aqr::flush_updates();
    CHECK(strokes(app.paint(), grey) == 0);
    high.set(9);
    aqr::flush_updates();

    value.set(0);
    aqr::flush_updates();
    CHECK(strokes(app.paint(), grey) == 2);
    app.click(down);
    aqr::flush_updates();
    CHECK(value() == 0);
    app.click(up);
    aqr::flush_updates();
    CHECK(value() == 1);
    CHECK(strokes(app.paint(), grey) == 0);

    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::press, .position = down, .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(value() == 0);
    CHECK(fills(app.paint(), colors.control_pressed) == pressed);
    value.set(3);
    aqr::flush_updates();
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + std::chrono::milliseconds(1000));
    aqr::flush_updates();
    CHECK(value() == 3);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::release, .position = down, .button = aqr::mouse_button::left});
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::press, .position = down, .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(value() == 2);
    const auto start = aqr::detail::timer_clock::now();
    aqr::detail::run_timers(start + std::chrono::milliseconds(400));
    aqr::detail::run_timers(start + std::chrono::milliseconds(450));
    aqr::flush_updates();
    CHECK(value() == 0);
    CHECK(fills(app.paint(), colors.control_pressed) == pressed);
    aqr::detail::run_timers(start + std::chrono::milliseconds(1000));
    CHECK(value() == 0);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::release, .position = down, .button = aqr::mouse_button::left});

    app.click(fields_center(field));
    app.key(aqr::key::end);
    app.type("9");
    CHECK(field.text() == "09");
    CHECK(strokes(app.paint(), grey) == 2);

    const auto defaults = aqr::resolve_style(aqr::field_style{}, aqr::default_theme());
    CHECK(*defaults.disabled == colors.disabled);
    CHECK(*defaults.disabled != *defaults.indicator);
}

TEST_CASE("fields.number_grouping_text") {
    using aqr::detail::format_number;
    using aqr::detail::parse_number;
    using aqr::detail::partial_number;
    CHECK(format_number(1234567, std::nullopt, ".", ",") == "1,234,567");
    CHECK(format_number(-123456, std::nullopt, ".", ",") == "-123,456");
    CHECK(format_number(123, std::nullopt, ".", ",") == "123");
    CHECK(format_number(-1234.5, 2, ",", ".") == "-1.234,50");
    CHECK(format_number(1000, std::nullopt, ".", "\u202f") == "1\u202f000");
    CHECK(parse_number<int>("1,2,34", ".", ",") == 1234);
    CHECK(parse_number<double>("-1.234,5", ",", ".") == -1234.5);
    CHECK(!parse_number<int>(",", ".", ","));
    CHECK(!parse_number<int>("1,234", "."));
    CHECK(partial_number("12,3", ".", false, std::nullopt, ","));
    CHECK(!partial_number("1.2,3", ".", false, std::nullopt, ","));
}

TEST_CASE("fields.number_input_grouping") {
    aqr::signal value = 1234567;
    std::vector<int> changes;
    const auto field = aqr::number_input(value).grouping().on_change([&](int number) { changes.push_back(number); });
    fixture app{aqr::column(field, aqr::button("Other"))};
    CHECK(field.text() == "1,234,567");
    app.key(aqr::key::tab);
    app.type("98,76");
    app.type("54");
    CHECK(field.text() == "98,7654");
    CHECK(!field.invalid());
    app.key(aqr::key::enter);
    CHECK(value() == 987654);
    CHECK(field.text() == "987,654");
    app.key(aqr::key::up);
    CHECK(field.text() == "987,655");
    CHECK(changes == std::vector<int>{987654, 987655});

    aqr::signal amount = 12345.5;
    const auto european = aqr::number_input(amount).grouping();
    fixture other{aqr::column(european), aqr::locale{.decimal_separator = ",", .group_separator = "."}};
    CHECK(european.text() == "12.345,5");
    const auto clash = aqr::number_input(amount).grouping();
    fixture third{aqr::column(clash), aqr::locale{.decimal_separator = ","}};
    CHECK(clash.text() == "12345,5");
}

TEST_CASE("fields.number_input_follows_app_locale") {
    aqr::signal amount = 12345.5;
    const auto field = aqr::number_input(amount).grouping();
    fixture app{aqr::column(field)};
    CHECK(field.text() == "12,345.5");

    aqr::set_locale(aqr::locale{.decimal_separator = ",", .group_separator = "."});
    aqr::flush_updates();
    CHECK(aqr::current_locale().decimal_separator == ",");
    CHECK(field.text() == "12.345,5");

    aqr::set_locale("en-GB");
    aqr::flush_updates();
    CHECK(aqr::current_locale() == aqr::locale_for("en-GB"));
    CHECK(field.text() == "12,345.5");
}

TEST_CASE("fields.optional_number_input") {
    aqr::signal<std::optional<int>> value{std::nullopt};
    std::vector<std::optional<int>> changes;
    const auto field = aqr::number_input(value).min(5).max(50).step(5).placeholder("Any").on_change([&](std::optional<int> number) {
        changes.push_back(number);
    });
    fixture app{aqr::column(field, aqr::button("Other"))};
    CHECK(field.text().empty());
    CHECK(!field.invalid());
    field.step_by(1);
    aqr::flush_updates();
    CHECK(value() == 10);
    CHECK(field.text() == "10");
    app.key(aqr::key::tab);
    app.key(aqr::key::backspace);
    CHECK(!field.invalid());
    app.key(aqr::key::enter);
    CHECK(!value());
    CHECK(field.text().empty());
    app.key(aqr::key::down);
    CHECK(value() == 5);
    app.type("-");
    CHECK(field.text() == "5");
    CHECK(changes == std::vector<std::optional<int>>{10, std::nullopt, 5});
}

TEST_CASE("fields.number_input_affixes") {
    aqr::signal unit = std::string("kg");
    const auto plain = aqr::number_input(5);
    const auto field = aqr::number_input(5).prefix("$").suffix(unit).step_buttons();
    fixture app{aqr::column(plain, field)};
    CHECK(field.describe() == R"(number_input("5", prefix "$", suffix "kg"))");
    const auto& frame = *field.widget_node_as<aqr::detail::field_node>();
    const auto text = node_of(frame.editor())->bounds();
    const auto plain_text = node_of(plain.widget_node_as<aqr::detail::field_node>()->editor())->bounds();
    CHECK(text.x > plain_text.x);
    CHECK(text.x + text.width < plain_text.x + plain_text.width);
    const auto bounds = node_of(field)->bounds();
    app.click({bounds.x + 10, bounds.y + bounds.height / 2});
    CHECK(node_of(frame.editor())->has_focus());
    unit.set("lb");
    aqr::flush_updates();
    CHECK(field.describe() == R"(number_input("5", prefix "$", suffix "lb"))");
}

TEST_CASE("fields.disabled_number_input") {
    aqr::signal value = 5;
    const auto field = aqr::number_input(value).step_buttons().disabled(true);
    fixture app{aqr::column(field)};
    CHECK(field.describe() == R"(number_input("5", disabled))");
    field.step_by(1);
    const auto bounds = node_of(field)->bounds();
    app.click({bounds.x + bounds.width - 6, bounds.y + 4});
    aqr::flush_updates();
    CHECK(value() == 5);
}

TEST_CASE("fields.menu_structure") {
    aqr::signal autosave = true;
    const auto menu = aqr::menu(
        aqr::menu_item("Open"),
        aqr::menu_separator(),
        aqr::menu_check("Autosave", autosave),
        aqr::submenu("Recent", aqr::menu_item("notes.txt"))
    );
    CHECK(menu.describe() == R"(menu[menu_item("Open"), menu_separator, menu_check("Autosave", true), submenu("Recent")])");
    CHECK(menu.items().size() == 4);

    const auto plain = aqr::menu_item("Open");
    const auto beside_check = aqr::menu_item("Open");
    menu_popup without{aqr::menu(plain)};
    menu_popup with{aqr::menu(beside_check, aqr::menu_check("Bold", autosave))};
    const aqr::menu_style style;
    const auto resolved = aqr::resolve_style(style, aqr::default_theme());
    CHECK(beside_check.measure(1).width == plain.measure(1).width + *resolved.checkbox.box_size + style.check_spacing);
}

TEST_CASE("fields.menu_radio") {
    aqr::signal size = 1;
    std::vector<int> changes;
    const auto record = [&](const int& value) { changes.push_back(value); };
    const auto small = aqr::menu_radio("Small", size, 1).on_change(record);
    const auto large = aqr::menu_radio("Large", size, 2).on_change(record);
    const auto huge = aqr::menu_radio("Huge", size, 3).disabled(true);
    menu_popup popup{aqr::menu(small, large, huge)};
    CHECK(popup.content.describe() == R"(menu[menu_radio("Small", true), menu_radio("Large", false), menu_radio("Huge", false)])");

    popup.click(large);
    CHECK(size() == 2);
    CHECK(changes == std::vector{2});
    CHECK(*popup.closes == 1);
    CHECK(small.describe() == R"(menu_radio("Small", false))");
    CHECK(large.describe() == R"(menu_radio("Large", true))");
    popup.click(large);
    CHECK(changes.size() == 1);
    CHECK(*popup.closes == 2);
    huge.click();
    CHECK(size() == 2);

    size.set(1);
    aqr::flush_updates();
    CHECK(small.describe() == R"(menu_radio("Small", true))");
    CHECK(changes.size() == 1);
    popup.key(aqr::key::home);
    popup.key(aqr::key::down);
    popup.key(aqr::key::enter);
    CHECK(size() == 2);
    CHECK(changes == std::vector{2, 2});

    const auto plain = aqr::menu_item("Open");
    const auto beside_radio = aqr::menu_item("Open");
    menu_popup without{aqr::menu(plain)};
    menu_popup with{aqr::menu(beside_radio, aqr::menu_radio("Small", size, 1))};
    const aqr::menu_style style;
    const auto resolved = aqr::resolve_style(style, aqr::default_theme());
    const auto from_theme = aqr::resolve_style(aqr::menu_style{}, aqr::default_theme(), aqr::control_metrics{.menu_check_size = 11});
    CHECK(*from_theme.checkbox.box_size == 11);
    CHECK(*from_theme.radio.circle_size == 11);
    CHECK(*resolved.checkbox.box_size == aqr::control_metrics{}.menu_check_size);
    CHECK(beside_radio.measure(1).width == plain.measure(1).width + std::max(*resolved.checkbox.box_size, *resolved.radio.circle_size) + style.check_spacing);
}

TEST_CASE("fields.menu_mark_outlines") {
    const aqr::color accent = aqr::rgb(0xff0000);
    const aqr::color border = aqr::rgb(0x00ff00);
    const aqr::color muted = aqr::rgb(0x0000ff);
    const auto colors = aqr::menu_style{
        .disabled_text = muted,
        .checkbox = {.border = border, .checked_background = accent},
        .radio = {.border = border, .checked_background = accent},
    };
    aqr::signal on = true;
    aqr::signal choice = 1;
    const auto plain = aqr::menu_item("Open").style(colors);
    const auto checked = aqr::menu_check("Bold", on).style(colors);
    const auto unchosen = aqr::menu_radio("Two", choice, 2).style(colors);
    const auto disabled = aqr::menu_radio("One", choice, 1).style(colors).disabled(true);
    menu_popup popup{aqr::menu(plain, checked, unchosen, disabled)};
    const auto count = [](const aqr::element& item, aqr::color color) {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        item.paint(frame);
        return std::ranges::count_if(frame.instances(), [&](const auto& instance) {
            return instance.color[0] == color.r && instance.color[1] == color.g && instance.color[2] == color.b;
        });
    };
    CHECK(count(plain, border) == 0);
    CHECK(count(plain, accent) == 0);
    CHECK(count(checked, accent) == 1);
    CHECK(count(checked, border) == 0);
    CHECK(count(unchosen, border) == 1);
    CHECK(count(unchosen, accent) == 0);
    CHECK(count(disabled, border) == 1);
    CHECK(count(disabled, accent) == 0);
    CHECK(count(disabled, muted) >= 1);
}

TEST_CASE("fields.menu_icon") {
    const auto red = aqr::image::from_rgba(1, 1, {255, 0, 0, 255});
    const aqr::menu_style style;
    const auto resolved = aqr::resolve_style(style, aqr::default_theme());
    const auto plain = aqr::menu_item("Open");
    const auto beside_icon = aqr::menu_item("Open");
    const auto with_icon = aqr::menu_item("Open").icon(red);
    menu_popup without{aqr::menu(plain)};
    menu_popup with{aqr::menu(beside_icon, with_icon)};
    const float column = *resolved.icon.size + style.check_spacing;
    CHECK(beside_icon.measure(1).width == plain.measure(1).width + column);
    CHECK(with_icon.measure(1).width == beside_icon.measure(1).width);

    aqr::signal on = true;
    const auto mixed = aqr::menu_item("Open");
    menu_popup both{aqr::menu(mixed, aqr::menu_check("Bold", on), aqr::submenu("Recent", aqr::menu_item("notes.txt")).icon(red))};
    CHECK(mixed.measure(1).width == plain.measure(1).width + std::max({*resolved.icon.size, *resolved.checkbox.box_size, *resolved.radio.circle_size}) + style.check_spacing);

    const auto tint = [](const aqr::element& item) {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        item.paint(frame);
        const auto drawn = std::ranges::find_if(frame.instances(), [](const auto& instance) { return instance.shape[2] == aqr::detail::kind_image; });
        return drawn == frame.instances().end() ? std::optional<aqr::color>{} : aqr::color{drawn->color[0], drawn->color[1], drawn->color[2], drawn->color[3]};
    };
    const auto text = *resolved.text.fill;
    const auto shown = tint(with_icon);
    CHECK((shown && shown->r == text.r && shown->g == text.g && shown->b == text.b));
    CHECK(!tint(beside_icon));
    const auto off = aqr::menu_item("Open").icon(red).disabled(true);
    menu_popup disabled{aqr::menu(off)};
    const auto muted = tint(off);
    CHECK((muted && muted->r == resolved.disabled_text->r && muted->b == resolved.disabled_text->b));
}

TEST_CASE("fields.menu_click") {
    int opened = 0;
    aqr::signal autosave = false;
    std::vector<bool> changes;
    const auto open = aqr::menu_item("Open").on_click([&] { ++opened; });
    const auto check = aqr::menu_check("Autosave", autosave).on_change([&](bool value) { changes.push_back(value); });
    menu_popup popup{aqr::menu(open, aqr::menu_separator(), check)};
    popup.click(open);
    CHECK(opened == 1);
    CHECK(*popup.closes == 1);
    popup.click(check);
    CHECK(autosave());
    CHECK(changes == std::vector{true});
    CHECK(*popup.closes == 2);
    CHECK(check.describe() == R"(menu_check("Autosave", true))");
    open.click();
    CHECK(opened == 2);
}

TEST_CASE("fields.menu_keyboard") {
    int chosen = 0;
    const auto first = aqr::menu_item("First").on_click([&] { chosen = 1; });
    const auto second = aqr::menu_item("Second").on_click([&] { chosen = 2; });
    const auto third = aqr::menu_item("Third").on_click([&] { chosen = 3; });
    menu_popup popup{aqr::menu(first, aqr::menu_separator(), second, third)};
    CHECK(popup.focused() == node_of(first));
    CHECK(!first.widget_node_as<aqr::detail::menu_item_node>()->highlighted());
    CHECK(popup.key(aqr::key::down));
    CHECK(popup.focused() == node_of(second));
    CHECK(second.widget_node_as<aqr::detail::menu_item_node>()->highlighted());
    popup.key(aqr::key::down);
    popup.key(aqr::key::down);
    CHECK(popup.focused() == node_of(first));
    popup.key(aqr::key::up);
    CHECK(popup.focused() == node_of(third));
    popup.key(aqr::key::home);
    CHECK(popup.focused() == node_of(first));
    popup.key(aqr::key::end);
    CHECK(popup.key(aqr::key::enter));
    CHECK(chosen == 3);
    CHECK(*popup.closes == 1);
    CHECK(!popup.key(aqr::key::left));
}

TEST_CASE("fields.submenu") {
    const auto recent = aqr::submenu("Recent", aqr::menu_item("notes.txt"), aqr::menu_item("todo.txt"));
    const auto quit = aqr::menu_item("Quit");
    menu_popup popup{aqr::menu(recent, quit)};
    CHECK(!recent.is_open());
    CHECK(aqr::detail::open_popups(popup.content).empty());
    CHECK(popup.key(aqr::key::right));
    CHECK(recent.is_open());
    const auto shown = aqr::detail::open_popups(popup.content);
    CHECK(shown.size() == 1);
    CHECK(shown.front().owner == node_of(recent));
    CHECK(shown.front().source->side == aqr::popup_side::end);
    CHECK(*popup.closes == 0);
    {
        menu_popup inner{shown.front().source->content};
        CHECK(inner.key(aqr::key::left));
        CHECK(!recent.is_open());
    }
    popup.move(recent);
    CHECK(recent.is_open());
    popup.move(quit);
    CHECK(!recent.is_open());
    CHECK(popup.focused() == node_of(quit));
}

TEST_CASE("fields.submenu_placement") {
    const auto recent = aqr::submenu("Recent", aqr::menu_item("notes.txt"));
    const auto list = aqr::menu(aqr::menu_item("Open"), recent);
    menu_popup popup{list};
    const auto source = node_of(recent)->popup();
    REQUIRE(source);
    REQUIRE(source->placement);
    const auto placed = source->placement();
    const auto frame = node_of(list)->bounds();
    const auto item = node_of(recent)->bounds();
    CHECK(item.x > frame.x);
    CHECK(placed.anchor.x == frame.x);
    CHECK(placed.anchor.width == frame.width);
    CHECK(placed.anchor.y == item.y);
    CHECK(placed.anchor.height == item.height);
    CHECK(placed.offset.x == 0);
    CHECK(placed.offset.y == -aqr::menu_style{}.padding.top);
}

TEST_CASE("fields.menu_button") {
    int opened = 0;
    const auto file = aqr::menu_button("File", aqr::menu_item("Open").on_click([&] { ++opened; }));
    fixture app{aqr::column(file)};
    CHECK(file.describe() == R"(button("File"))");
    app.click(fields_center(file));
    const auto shown = aqr::detail::open_popups(app.shown.content());
    CHECK(shown.size() == 1);
    CHECK(shown.front().owner == node_of(file));
    CHECK(shown.front().source->content.describe() == R"(menu[menu_item("Open")])");
    app.click(fields_center(file));
    CHECK(aqr::detail::open_popups(app.shown.content()).empty());
}

TEST_CASE("fields.context_menu") {
    const auto inner = aqr::button("Inner").context_menu(aqr::menu(aqr::menu_item("Inner action")));
    const auto outer = aqr::column(aqr::label("Text"), inner).context_menu(aqr::menu(aqr::menu_item("Outer action")));
    fixture app{aqr::column(outer)};
    const auto right_click = [&](aqr::point position) {
        app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::right});
        app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::right});
    };
    app.click(fields_center(inner));
    CHECK(aqr::detail::open_popups(app.shown.content()).empty());
    const auto position = fields_center(inner);
    right_click(position);
    auto shown = aqr::detail::open_popups(app.shown.content());
    CHECK(shown.size() == 1);
    CHECK(shown.front().owner == node_of(inner));
    CHECK(shown.front().source->content.describe() == R"(menu[menu_item("Inner action")])");
    const auto anchor = shown.front().source->anchor;
    CHECK((anchor && anchor->x == position.x && anchor->y == position.y && anchor->width == 0));
    shown.front().source->open.set(false);

    const auto label_bounds = node_of(outer)->bounds();
    right_click({label_bounds.x + 2, label_bounds.y + 2});
    shown = aqr::detail::open_popups(app.shown.content());
    CHECK(shown.size() == 1);
    CHECK(shown.front().owner == node_of(outer));
}

TEST_CASE("fields.disabled_options") {
    aqr::signal value = std::string("Red");
    aqr::signal green_off = true;
    const auto field = aqr::select(value, color_names).option_disabled([=](const std::string& color) { return color == "Green" && green_off(); });
    fixture app{aqr::column(field)};
    option_popup popup{field};
    popup.key(aqr::key::down);
    CHECK(popup.list->highlighted() == 2u);
    popup.key(aqr::key::up);
    CHECK(popup.list->highlighted() == 0u);
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::move, .position = popup.row(1)});
    CHECK(popup.list->highlighted() == 0u);
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::press, .position = popup.row(1), .button = aqr::mouse_button::left});
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::release, .position = popup.row(1), .button = aqr::mouse_button::left});
    popup.type("g");
    CHECK(popup.list->highlighted() == 0u);
    field.choose(1);
    CHECK(value() == "Red");
    green_off.set(false);
    aqr::flush_updates();
    popup.key(aqr::key::down);
    CHECK(popup.list->highlighted() == 1u);
    popup.key(aqr::key::enter);
    CHECK(value() == "Green");

    aqr::signal values = std::vector<int>{};
    const auto numbers = aqr::multi_select(values, std::vector{1, 2, 3}, [](const std::vector<int>&) { return std::string("Numbers"); })
                             .option_disabled([](int number) { return number == 2; });
    fixture other{aqr::column(numbers)};
    numbers.toggle(1);
    numbers.toggle(2);
    CHECK(values() == std::vector{3});
}

TEST_CASE("fields.select_list_model") {
    aqr::list_model<std::string> model(std::vector<std::string>{"Red", "Green"});
    aqr::signal value = std::string("Green");
    const auto field = aqr::select(value, model);
    fixture app{aqr::column(field)};
    option_popup popup{field};
    CHECK(popup.list->describe() == "options(2)");
    model.push_back("Blue");
    aqr::flush_updates();
    CHECK(popup.list->describe() == "options(3)");
    model.set(1, "Lime");
    aqr::flush_updates();
    CHECK(field.describe() == R"(select(""))");
    field.choose(2);
    CHECK(value() == "Blue");
}

TEST_CASE("fields.disabled_menu_items") {
    aqr::signal locked = true;
    aqr::signal bold = false;
    int saved = 0;
    const auto save = aqr::menu_item("Save").on_click([&] { ++saved; }).disabled([=] { return locked(); });
    const auto quit = aqr::menu_item("Quit");
    const auto check = aqr::menu_check("Bold", bold).disabled(true);
    const auto more = aqr::submenu("More", aqr::menu_item("Other")).disabled(true);
    menu_popup popup{aqr::menu(save, check, more, quit)};
    CHECK(popup.focused() == node_of(quit));
    popup.click(save);
    save.click();
    check.click();
    CHECK(saved == 0);
    CHECK(!bold());
    CHECK(*popup.closes == 0);
    popup.move(more);
    CHECK(!more.is_open());
    popup.key(aqr::key::up);
    CHECK(popup.focused() == node_of(quit));
    locked.set(false);
    aqr::flush_updates();
    popup.key(aqr::key::up);
    CHECK(popup.focused() == node_of(save));
    popup.key(aqr::key::enter);
    CHECK(saved == 1);
}

TEST_CASE("fields.keyboard_context_menu") {
    const auto inner = aqr::button("Inner");
    const auto outer = aqr::column(inner).context_menu(aqr::menu(aqr::menu_item("Action")));
    fixture app{aqr::column(outer, aqr::button("Other"))};
    CHECK(!app.key(aqr::key::menu));
    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::menu));
    auto shown = aqr::detail::open_popups(app.shown.content());
    CHECK(shown.size() == 1);
    CHECK(shown.front().owner == node_of(outer));
    const auto anchor = shown.front().source->anchor;
    CHECK((anchor && anchor->y == node_of(inner)->bounds().y && anchor->height == node_of(inner)->bounds().height));
    shown.front().source->open.set(false);
    CHECK(app.key(aqr::key::f10, {.shift = true}));
    CHECK(aqr::detail::open_popups(app.shown.content()).size() == 1);
    aqr::detail::open_popups(app.shown.content()).front().source->open.set(false);
    CHECK(!app.key(aqr::key::f10));
    CHECK(!app.key(aqr::key::menu, {.control = true}));
}

TEST_CASE("fields.shortcut_text") {
    CHECK(aqr::shortcut_text({.key = aqr::key::s, .modifiers = {.control = true}}) == "Ctrl+S");
    CHECK(aqr::shortcut_text({.key = aqr::key::z, .modifiers = {.shift = true, .control = true}}) == "Shift+Ctrl+Z");
    CHECK(aqr::shortcut_text({.key = aqr::key::f5, .modifiers = {}}) == "F5");
    CHECK(aqr::shortcut_text({.key = aqr::key::del, .modifiers = {.alt = true}}) == "Alt+Delete");
    CHECK(aqr::shortcut_text({.key = aqr::key::digit_1, .modifiers = {.control = true}}) == "Ctrl+1");
    CHECK(aqr::shortcut_text({.key = aqr::key::plus, .modifiers = {.control = true}}) == "Ctrl++");
    CHECK(aqr::shortcut_text({.key = aqr::key::backslash, .modifiers = {}}) == "\\");
    const aqr::translation_overrides german{
        {"shortcut.shift", "Shift", "Umschalt"},
        {"shortcut.control", "Ctrl", "Strg"},
        {"shortcut.del", "Delete", "Entf"},
    };
    CHECK(aqr::shortcut_text({.key = aqr::key::z, .modifiers = {.shift = true, .control = true}}, german) == "Umschalt+Strg+Z");
    CHECK(aqr::shortcut_text({.key = aqr::key::del, .modifiers = {.alt = true}}, german) == "Alt+Entf");

    for (const char character : std::string_view("0123456789!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~")) {
        const auto value = aqr::key_for_character(character);
        CHECK(value != aqr::key::unknown);
        CHECK(aqr::key_character(value) == character);
        CHECK(aqr::shortcut_text({.key = value, .modifiers = {}}) == std::string(1, character));
    }

    CHECK(aqr::key_for_character('a') == aqr::key::unknown);
    CHECK(!aqr::key_character(aqr::key::a));
    const aqr::shortcut save{.key = aqr::key::s, .modifiers = {.control = true}};
    CHECK(save.matches({.type = aqr::key_event_type::press, .key = aqr::key::s, .modifiers = {.control = true}, .text = {}}));
    CHECK(!save.matches({.type = aqr::key_event_type::press, .key = aqr::key::s, .modifiers = {.shift = true, .control = true}, .text = {}}));
    CHECK(!save.matches({.type = aqr::key_event_type::repeat, .key = aqr::key::s, .modifiers = {.control = true}, .text = {}}));
}

TEST_CASE("fields.number_input_dynamic_options") {
    aqr::signal value = 1000;
    aqr::signal size = 5;
    aqr::signal grouped = false;
    aqr::signal buttons = false;
    const auto field = aqr::number_input(value).step(size).grouping(grouped).step_buttons(buttons);
    fixture app{aqr::column(field)};
    CHECK(field.text() == "1000");
    const auto bounds = node_of(field)->bounds();
    const auto padding = aqr::control_metrics{}.field_padding;
    const float button = bounds.height - padding.top - padding.bottom;
    const aqr::point up{bounds.x + bounds.width - padding.end - button / 2, bounds.y + bounds.height / 2};
    const auto click_up = [&] {
        app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::press, .position = up, .button = aqr::mouse_button::left});
        app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::release, .position = up, .button = aqr::mouse_button::left});
        aqr::flush_updates();
    };
    click_up();
    CHECK(value() == 1000);

    field.step_by(1);
    CHECK(value() == 1005);
    size.set(10);
    grouped.set(true);
    buttons.set(true);
    aqr::flush_updates();
    app.paint();
    click_up();
    CHECK(value() == 1010);
    CHECK(field.text() == "1,010");

    size.set(0);
    CHECK_ABORTS(field.step_by(1));
}

TEST_CASE("fields.menu_shortcuts") {
    {
        const auto plain = aqr::menu_item("Save");
        const auto with_keys = aqr::menu_item("Save").shortcut({.key = aqr::key::s, .modifiers = {.control = true}});
        menu_popup without{aqr::menu(plain)};
        menu_popup with{aqr::menu(with_keys)};
        CHECK(with_keys.measure(1).width > plain.measure(1).width + aqr::menu_style{}.shortcut_spacing);
    }

    {
        aqr::signal keys = std::optional(aqr::shortcut{.key = aqr::key::s, .modifiers = {.control = true}});
        const auto plain = aqr::menu_item("Save");
        const auto item = aqr::menu_item("Save").shortcut(keys);
        menu_popup without{aqr::menu(plain)};
        menu_popup with{aqr::menu(item)};
        const float shown = item.measure(1).width;
        CHECK(shown > plain.measure(1).width);
        keys.set(std::nullopt);
        aqr::flush_updates();
        CHECK(item.measure(1).width == plain.measure(1).width);
        keys.set(aqr::shortcut{.key = aqr::key::s, .modifiers = {.shift = true, .control = true}});
        aqr::flush_updates();
        CHECK(item.measure(1).width > shown);
        CHECK_ABORTS({ keys.set(aqr::shortcut{});
            aqr::flush_updates(); });
    }

    {
        const auto item = aqr::menu_item("Save").shortcut({.key = aqr::key::s, .modifiers = {.control = true}});
        aqr::signal words = aqr::translation_overrides{};
        aqr::element content = aqr::provide(words, aqr::menu(item));
        aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
        aqr::flush_updates();
        const auto shortcut = [&] {
            aqr::a11y::node into;
            node_of(item)->describe_accessibility(into);
            return into.shortcut;
        };
        CHECK(shortcut() == "Ctrl+S");
        const float english = item.measure(1).width;
        const auto previous_language = aqr::language();
        aqr::set_language("de-DE");
        aqr::flush_updates();
        CHECK(shortcut() == "Strg+S");

        words.set({{"shortcut.control", "Ctrl", "Steuerung"}});
        aqr::flush_updates();
        CHECK(shortcut() == "Steuerung+S");
        CHECK(item.measure(1).width > english);
        words.set({});
        aqr::flush_updates();
        CHECK(shortcut() == "Strg+S");
        aqr::set_language(previous_language);
        aqr::flush_updates();
        aqr::detail::element_access::unmount(content);
    }

    int saved = 0;
    int undone = 0;
    int inspected = 0;
    aqr::signal locked = false;
    aqr::signal bold = false;
    const auto field = aqr::text_input("text");
    const auto inner = aqr::button("Inner");
    const auto area = aqr::column(inner).context_menu(
        aqr::menu(aqr::menu_item("Inspect").shortcut({.key = aqr::key::i, .modifiers = {.control = true}}).on_click([&] { ++inspected; }))
    );
    fixture app{aqr::column(
        aqr::menu_button(
            "File",
            aqr::menu_item("Save").shortcut({.key = aqr::key::s, .modifiers = {.control = true}}).on_click([&] { ++saved; }).disabled([=] { return locked(); }),
            aqr::submenu("Format", aqr::menu_check("Bold", bold).shortcut({.key = aqr::key::b, .modifiers = {.control = true}}))
        ),
        aqr::menu_button("Edit", aqr::menu_item("Undo").shortcut({.key = aqr::key::z, .modifiers = {.control = true}}).on_click([&] { ++undone; })),
        field,
        area
    )};
    CHECK(app.key(aqr::key::s, {.control = true}));
    CHECK(saved == 1);
    CHECK(!app.key(aqr::key::s, {.shift = true, .control = true}));
    CHECK(saved == 1);
    CHECK(app.key(aqr::key::b, {.control = true}));
    CHECK(bold());
    locked.set(true);
    aqr::flush_updates();
    CHECK(!app.key(aqr::key::s, {.control = true}));
    CHECK(saved == 1);
    CHECK(app.key(aqr::key::z, {.control = true}));
    CHECK(undone == 1);
    app.click(fields_center(field));
    app.key(aqr::key::z, {.control = true});
    CHECK(undone == 1);
    CHECK(!app.key(aqr::key::i, {.control = true}));
    CHECK(inspected == 0);
    app.click(fields_center(inner));
    CHECK(app.key(aqr::key::i, {.control = true}));
    CHECK(inspected == 1);
}

struct menu_bar_app {
    aqr::submenu recent = aqr::submenu("Recent", aqr::menu_item("notes.txt"));
    aqr::menu_bar_item file = aqr::menu_bar_item("File", aqr::menu_item("Open"), recent);
    aqr::menu_bar_item edit = aqr::menu_bar_item("Edit", aqr::menu_item("Copy"));
    aqr::menu_bar_item view = aqr::menu_bar_item("View", aqr::menu_item("Zoom"));
    aqr::menu_bar bar = aqr::menu_bar(file, edit, view);
    aqr::text_input field = aqr::text_input("text");
    fixture app{aqr::window(aqr::column(field)).menu_bar(bar)};
    aqr::element file_title = title(0);
    aqr::element edit_title = title(1);
    aqr::element view_title = title(2);

    aqr::element title(std::size_t index) const {
        std::vector<aqr::element> parts;
        node_of(app.shown.root())->for_each_child([&](const aqr::element& part) { parts.push_back(part); });
        std::vector<aqr::element> found;
        std::function<void(const aqr::element&)> visit = [&](const aqr::element& from) {
            if (from.widget_node_as<aqr::detail::menu_bar_item_node>()) {
                found.push_back(from);
                return;
            }

            node_of(from)->for_each_child(visit);
        };
        visit(parts.at(parts.size() - 2));
        return found.at(index);
    }

    void mouse(aqr::mouse_event_type type, const aqr::element& target) {
        app.mouse.dispatch(app.shown.root(), {.type = type, .position = fields_center(target), .button = aqr::mouse_button::left});
        aqr::flush_updates();
    }

    std::vector<aqr::detail::open_popup> shown() const { return aqr::detail::open_popups(app.shown.root()); }
    std::shared_ptr<aqr::detail::node> focused() const { return aqr::detail::element_access::updates(app.shown.root())->focused.lock(); }
};

TEST_CASE("fields.menu_bar_window") {
    menu_bar_app test;
    CHECK(test.app.shown.root().describe() == R"(window[menu_bar[menu_bar_item("File"), menu_bar_item("Edit"), menu_bar_item("View")], column(0)[text_input("text")]])");
    CHECK(test.bar.describe() == R"(menu_bar[menu_bar_item("File"), menu_bar_item("Edit"), menu_bar_item("View")])");
    const aqr::window plain(test.field);
    CHECK(plain.root().describe() == test.field.describe());

    menu_bar_app padded;
    padded.app.shown.padding(aqr::insets::uniform(16));
    padded.app.paint();
    const auto frame = node_of(padded.app.shown.root())->bounds();
    const auto title = node_of(padded.file_title)->bounds();
    const auto field = node_of(padded.field)->bounds();
    CHECK(title.y > 0);
    CHECK(title.y < 16);
    CHECK(field.x == 16);
    CHECK(field.width == 400 - 32);
    CHECK(field.y == title.y + title.height + aqr::menu_bar_style{}.padding.bottom + 16);
    CHECK(frame.width == 400);
    CHECK(frame.height == 300);
}

TEST_CASE("fields.menu_bar_placement") {
    menu_bar_app test;
    test.bar.open(1);
    const auto shown = test.shown();
    REQUIRE(shown.size() == 1);
    REQUIRE(shown.front().source->placement);
    const auto placed = shown.front().source->placement();
    const auto row = node_of(aqr::detail::menu_bar_access::row(test.bar))->bounds();
    const auto title = node_of(test.edit_title)->bounds();
    CHECK(title.height < row.height);
    CHECK(placed.anchor.x == title.x);
    CHECK(placed.anchor.width == title.width);
    CHECK(placed.anchor.y == row.y);
    CHECK(placed.anchor.height == row.height);
    CHECK(placed.offset.x == 0);
    CHECK(placed.offset.y == 0);
}

TEST_CASE("fields.menu_bar_mouse") {
    menu_bar_app test;
    CHECK(test.file.content().describe() == R"(menu[menu_item("Open"), submenu("Recent")])");
    CHECK(!test.bar.open_menu());
    test.mouse(aqr::mouse_event_type::move, test.edit_title);
    CHECK(!test.bar.open_menu());
    test.app.click(fields_center(test.field));
    test.mouse(aqr::mouse_event_type::press, test.file_title);
    CHECK(test.bar.open_menu() == 0u);
    CHECK(test.file.is_open());
    CHECK(test.shown().size() == 1);
    CHECK(test.shown().front().owner == node_of(test.file_title));
    CHECK(test.focused() == node_of(test.field));
    test.mouse(aqr::mouse_event_type::release, test.file_title);
    CHECK(test.file.is_open());
    test.mouse(aqr::mouse_event_type::move, test.edit_title);
    CHECK(test.bar.open_menu() == 1u);
    CHECK(!test.file.is_open());
    CHECK(test.edit.is_open());
    CHECK(test.shown().size() == 1);
    CHECK(test.shown().front().owner == node_of(test.edit_title));
    test.mouse(aqr::mouse_event_type::press, test.edit_title);
    CHECK(!test.bar.open_menu());
    CHECK(test.shown().empty());
    test.mouse(aqr::mouse_event_type::release, test.edit_title);
    test.mouse(aqr::mouse_event_type::move, test.view_title);
    CHECK(!test.bar.open_menu());
    test.bar.open(2);
    CHECK(test.view.is_open());
    test.shown().front().source->open.set(false);
    aqr::flush_updates();
    CHECK(!test.bar.open_menu());
    test.bar.open(1);
    test.bar.close();
    CHECK(!test.bar.open_menu());
    CHECK(!test.edit.is_open());
    CHECK_ABORTS(test.bar.open(3));
}

TEST_CASE("fields.menu_bar_keyboard") {
    menu_bar_app test;
    CHECK(!test.app.key(aqr::key::f10, {.control = true}));
    CHECK(test.app.key(aqr::key::f10));
    CHECK(test.bar.open_menu() == 0u);
    CHECK(test.shown().size() == 1);
    CHECK(test.shown().front().source->show_focus());
    {
        menu_popup menu{test.file.content(), test.file_title};
        CHECK(menu.key(aqr::key::right));
        CHECK(test.bar.open_menu() == 1u);
        CHECK(!test.file.is_open());
        CHECK(test.edit.is_open());
    }
    {
        menu_popup menu{test.edit.content(), test.edit_title};
        menu.key(aqr::key::left);
        CHECK(test.bar.open_menu() == 0u);
    }
    {
        menu_popup menu{test.file.content(), test.file_title};
        menu.key(aqr::key::left);
        CHECK(test.bar.open_menu() == 2u);
    }
    {
        menu_popup menu{test.view.content(), test.view_title};
        CHECK(menu.key(aqr::key::f10));
        CHECK(!test.bar.open_menu());
        CHECK(!test.view.is_open());
    }
    test.bar.open(0);
    menu_popup menu{test.file.content(), test.file_title};
    menu.key(aqr::key::down);
    CHECK(menu.key(aqr::key::right));
    CHECK(test.recent.is_open());
    CHECK(test.bar.open_menu() == 0u);
    {
        const auto opened = aqr::detail::open_popups(menu.content).front();
        menu_popup inner{opened.source->content, aqr::element(opened.owner)};
        CHECK(inner.key(aqr::key::left));
        CHECK(!test.recent.is_open());
        CHECK(test.bar.open_menu() == 0u);
    }
    menu.key(aqr::key::right);
    {
        const auto opened = aqr::detail::open_popups(menu.content).front();
        menu_popup inner{opened.source->content, aqr::element(opened.owner)};
        CHECK(inner.key(aqr::key::right));
        CHECK(test.bar.open_menu() == 1u);
    }
}

struct city {
    std::string name;
    std::string country;
    bool operator==(const city&) const = default;
};

const std::vector<city> cities = {{"Paris", "France"}, {"Madrid", "Spain"}, {"Malaga", "Spain"}, {"Rome", "Italy"}};

std::string city_name(const city& place) {
    return place.name;
}

std::string lowercase(std::string_view text) {
    return text | std::views::transform([](char letter) { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); }) |
           std::ranges::to<std::string>();
}

bool city_matches(std::string_view text, const city& place) {
    return lowercase(place.name).contains(lowercase(text));
}

TEST_CASE("fields.combobox_without_search") {
    aqr::signal value = cities[0];
    const auto field = aqr::combobox(value, cities, city_name);
    fixture app{aqr::column(field)};
    CHECK(field.describe() == R"(combobox("Paris"))");
    app.click(fields_center(field));
    CHECK(field.is_open());
    const auto shown = aqr::detail::open_popups(app.shown.content());
    CHECK(shown.size() == 1);
    CHECK(shown.front().source->grab);
    option_popup popup{field};
    popup.rows = cities.size();
    popup.type("r");
    CHECK(popup.list->highlighted() == 3u);
    popup.key(aqr::key::enter);
    CHECK(value() == cities[3]);
    CHECK(field.describe() == R"(combobox("Rome"))");
    CHECK_ABORTS(aqr::combobox(cities[0], cities, {}));
}

TEST_CASE("fields.combobox_search") {
    aqr::signal value = cities[0];
    std::vector<std::string> changes;
    const auto field = aqr::combobox(value, cities, city_name).search(city_matches).on_change([&](const city& place) {
        changes.push_back(place.name);
    });
    fixture app{aqr::column(field, aqr::button("Other"))};
    CHECK(field.text() == "Paris");
    CHECK(field.describe() == R"(combobox("Paris"))");
    app.key(aqr::key::tab);
    app.type("m");
    app.type("a");
    CHECK(field.text() == "ma");
    CHECK(field.is_open());
    const auto shown = aqr::detail::open_popups(app.shown.content());
    CHECK(shown.size() == 1);
    CHECK(!shown.front().source->grab);
    option_popup popup{field};
    CHECK(popup.list->describe() == "options(2)");
    CHECK(popup.list->highlighted() == 0u);
    CHECK(app.key(aqr::key::down));
    CHECK(popup.list->highlighted() == 1u);
    CHECK(app.key(aqr::key::enter));
    CHECK(value() == cities[2]);
    CHECK(changes == std::vector<std::string>{"Malaga"});
    CHECK(!field.is_open());
    CHECK(field.text() == "Malaga");
    app.type("x");
    CHECK(field.text() == "Malagax");
    CHECK(popup.list->describe() == "options(0)");
}

TEST_CASE("fields.combobox_revert") {
    aqr::signal value = cities[1];
    const auto field = aqr::combobox(value, cities, city_name).search(city_matches);
    fixture app{aqr::column(field, aqr::button("Other"))};
    app.key(aqr::key::tab);
    app.type("zz");
    CHECK(field.is_open());
    CHECK(app.key(aqr::key::escape));
    CHECK(!field.is_open());
    CHECK(field.text() == "zz");
    CHECK(app.key(aqr::key::escape));
    CHECK(field.text() == "Madrid");
    CHECK(!app.key(aqr::key::escape));
    CHECK(app.key(aqr::key::down));
    CHECK(field.is_open());
    {
        option_popup popup{field};
        CHECK(popup.list->describe() == "options(4)");
        CHECK(popup.list->highlighted() == 1u);
    }
    app.type("q");
    app.key(aqr::key::tab);
    CHECK(field.text() == "Madrid");
    CHECK(!field.is_open());
    CHECK(value() == cities[1]);
    value.set(cities[3]);
    aqr::flush_updates();
    CHECK(field.text() == "Rome");
}

TEST_CASE("fields.combobox_mouse") {
    aqr::signal value = cities[0];
    const auto field = aqr::combobox(value, cities, city_name).search(city_matches).placeholder("City");
    fixture app{aqr::column(field)};
    app.click(fields_center(field));
    CHECK(aqr::detail::element_access::updates(app.shown.content())->focused.lock() != nullptr);
    const auto bounds = node_of(field)->bounds();
    app.click({bounds.x + bounds.width - 6, bounds.y + bounds.height / 2});
    CHECK(field.is_open());
    option_popup popup{field};
    popup.rows = cities.size();
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::press, .position = popup.row(1), .button = aqr::mouse_button::left});
    popup.mouse.dispatch(popup.content, {.type = aqr::mouse_event_type::release, .position = popup.row(1), .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(value() == cities[1]);
    CHECK(field.text() == "Madrid");
    value.set(city{"Oslo", "Norway"});
    aqr::flush_updates();
    CHECK(field.text().empty());
}

TEST_CASE("fields.popups_open_on_press") {
    aqr::signal value = std::string("Red");
    const auto field = aqr::select(value, color_names);
    const auto file = aqr::menu_button("File", aqr::menu_item("Open"));
    fixture app{aqr::column(field, file)};
    const auto press = [&](const aqr::element& target) {
        app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = fields_center(target), .button = aqr::mouse_button::left});
    };
    const auto release = [&](const aqr::element& target) {
        app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = fields_center(target), .button = aqr::mouse_button::left});
    };
    press(field);
    CHECK(field.is_open());
    release(field);
    CHECK(field.is_open());
    press(field);
    CHECK(!field.is_open());
    release(field);
    press(file);
    CHECK(aqr::detail::open_popups(app.shown.content()).size() == 1);
    release(file);
    CHECK(aqr::detail::open_popups(app.shown.content()).size() == 1);
}

TEST_CASE("fields.release_chooses") {
    aqr::signal value = std::string("Red");
    const auto field = aqr::select(value, color_names);
    fixture app{aqr::column(field)};
    option_popup list{field};
    list.mouse.dispatch(list.content, {.type = aqr::mouse_event_type::release, .position = list.row(2), .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(value() == "Blue");

    int opened = 0;
    const auto open = aqr::menu_item("Open").on_click([&] { ++opened; });
    menu_popup menu{aqr::menu(open)};
    menu.mouse.dispatch(menu.content, {.type = aqr::mouse_event_type::release, .position = fields_center(open), .button = aqr::mouse_button::left});
    CHECK(opened == 1);
}

TEST_CASE("fields.disabled_menu_bar") {
    menu_bar_app test;
    const auto file_state = test.file.observe_state();
    const auto bar_state = test.bar.observe_state();
    CHECK(!file_state().disabled);
    CHECK(!bar_state().disabled);
    test.file.disabled(true);
    aqr::flush_updates();
    CHECK(file_state().disabled);
    CHECK(test.bar.describe() == R"(menu_bar[menu_bar_item("File", disabled), menu_bar_item("Edit"), menu_bar_item("View")])");
    test.mouse(aqr::mouse_event_type::press, test.file_title);
    test.bar.open(0);
    aqr::flush_updates();
    CHECK(!test.bar.open_menu());
    CHECK(test.app.key(aqr::key::f10));
    CHECK(test.bar.open_menu() == 1u);
    {
        menu_popup menu{test.edit.content(), test.edit_title};
        menu.key(aqr::key::left);
        CHECK(test.bar.open_menu() == 2u);
    }
    test.bar.close();
    aqr::flush_updates();
    test.bar.disabled(true);
    aqr::flush_updates();
    CHECK(bar_state().disabled);
    CHECK(!test.app.key(aqr::key::f10));
    CHECK(!test.bar.open_menu());
}

std::shared_ptr<aqr::detail::node> find_node(const std::shared_ptr<aqr::detail::node>& from, std::string_view name) {
    if (!from) {
        return nullptr;
    }

    if (from->describe().starts_with(name)) {
        return from;
    }

    std::shared_ptr<aqr::detail::node> found;
    from->for_each_child([&](const aqr::element& child) {
        if (!found) {
            found = find_node(node_of(child), name);
        }
    });
    return found;
}

aqr::point middle(aqr::rect area) {
    return {area.x + area.width / 2, area.y + area.height / 2};
}

bool near_color(aqr::color a, aqr::color b) {
    return std::abs(a.r - b.r) < 0.01f && std::abs(a.g - b.g) < 0.01f && std::abs(a.b - b.b) < 0.01f && std::abs(a.a - b.a) < 0.01f;
}

void drag(fixture& app, aqr::point from, aqr::point to) {
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::press, .position = from, .button = aqr::mouse_button::left});
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::move, .position = to});
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::release, .position = to, .button = aqr::mouse_button::left});
    aqr::flush_updates();
}

TEST_CASE("fields.color_editor_spectrum") {
    aqr::signal value = aqr::rgb(0x00ff00);
    std::vector<aqr::color> changes;
    const auto editor = aqr::color_editor(value).on_change([&](aqr::color next) { changes.push_back(next); });
    fixture app{aqr::column(editor)};
    CHECK(editor.describe().starts_with(
        "color_editor(#00ff00)[column(8)[color_spectrum, row(8, cross center)[color_preview(#00ff00), layout_item(1)[column(8, center)[hue_strip, when[empty]]]]"
    ));
    const auto spectrum = find_node(node_of(editor), "color_spectrum");
    const auto area = spectrum->bounds();

    app.click(middle(area));
    aqr::flush_updates();
    CHECK(near_color(value(), {0.25f, 0.5f, 0.25f, 1}));
    CHECK(changes.size() == 1);
    drag(app, middle(area), {area.x - 20, area.y + area.height + 20});
    CHECK(value() == aqr::color{0, 0, 0, 1});
    CHECK(std::abs(editor.shown().h - 1.0f / 3) < 1e-5f);
    CHECK(editor.shown().s == 0);

    const auto hue = find_node(node_of(editor), "hue_strip");
    app.click(middle(hue->bounds()));
    aqr::flush_updates();
    CHECK(std::abs(editor.shown().h - 0.5f) < 0.01f);
    CHECK(value() == aqr::color{0, 0, 0, 1});
    drag(app, {area.x + area.width - 0.5f, area.y}, {area.x + area.width + 10, area.y});
    CHECK(near_color(value(), aqr::rgb(0x00ffff)));
}

TEST_CASE("fields.color_editor_keys") {
    aqr::signal value = aqr::rgb(0xff0000);
    const auto editor = aqr::color_editor(value);
    fixture app{aqr::column(editor)};
    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::left));
    CHECK(std::abs(editor.shown().s - 0.99f) < 1e-5f);
    app.key(aqr::key::end);
    app.key(aqr::key::tab);
    app.key(aqr::key::page_down);
    CHECK(std::abs(editor.shown().v - 0.9f) < 1e-5f);
    CHECK(editor.shown().s == 1);
    app.key(aqr::key::home);
    CHECK(value() == aqr::color{0, 0, 0, 1});
    app.key(aqr::key::end);
    CHECK(value() == aqr::rgb(0xff0000));
    app.key(aqr::key::tab);
    app.key(aqr::key::right);
    CHECK(std::abs(editor.shown().h - 0.01f) < 1e-5f);
    app.key(aqr::key::end);
    CHECK(editor.shown().h == 1);
    CHECK(near_color(value(), aqr::rgb(0xff0000)));
    CHECK(!app.key(aqr::key::a));
}

TEST_CASE("fields.color_editor_keeps_hue") {
    aqr::signal value = aqr::rgb(0x3366cc);
    const auto editor = aqr::color_editor(value);
    fixture app{aqr::column(editor)};
    const float hue = editor.shown().h;
    value.set({0.5f, 0.5f, 0.5f, 1});
    aqr::flush_updates();
    CHECK(editor.shown().h == hue);
    CHECK(editor.shown().s == 0);
    CHECK(editor.shown().v == 0.5f);
    value.set({0, 0, 0, 1});
    aqr::flush_updates();
    CHECK(editor.shown().h == hue);
    CHECK(editor.shown().s == 0);
    editor.set({0.2f, 0.2f, 0.2f, 1});
    CHECK(editor.shown().h == hue);
    CHECK(value() == aqr::color{0.2f, 0.2f, 0.2f, 1});
}

TEST_CASE("fields.color_editor_fields") {
    aqr::signal value = aqr::rgb(0xff0000);
    const auto editor = aqr::color_editor(value);
    fixture app{aqr::column(editor, aqr::button("Other"))};
    const auto hex = find_node(node_of(editor), "text_input");
    CHECK(hex->describe() == R"(text_input("#ff0000"))");

    for (int count = 0; count < 4; ++count) {
        app.key(aqr::key::tab);
    }

    app.type("#00");
    app.type("g");
    app.type("f");
    CHECK(hex->describe() == R"(text_input("#00f"))");
    app.key(aqr::key::enter);
    CHECK(value() == aqr::rgb(0x0000ff));
    CHECK(hex->describe() == R"(text_input("#0000ff"))");
    app.key(aqr::key::backspace);
    app.key(aqr::key::escape);
    CHECK(hex->describe() == R"(text_input("#0000ff"))");
    app.key(aqr::key::end);
    app.key(aqr::key::backspace);
    app.key(aqr::key::enter);
    CHECK(hex->describe() == R"(text_input("#0000f"))");
    app.key(aqr::key::tab);
    CHECK(hex->describe() == R"(text_input("#0000ff"))");
    CHECK(value() == aqr::rgb(0x0000ff));

    app.type("128");
    app.key(aqr::key::enter);
    CHECK(value() == aqr::color{128 / 255.0f, 0, 1, 1});
    app.key(aqr::key::tab, {.shift = true});
    app.type("#ff000080");
    app.key(aqr::key::tab);
    CHECK(value() == aqr::rgb(0xff0000));
}

TEST_CASE("fields.color_editor_alpha") {
    aqr::signal value = aqr::rgb(0xff0000).with_alpha(0.5f);
    const auto editor = aqr::color_editor(value);
    fixture app{aqr::column(editor)};
    CHECK(!find_node(node_of(editor), "alpha_strip"));
    CHECK(find_node(node_of(editor), "text_input")->describe() == R"(text_input("#ff0000"))");
    editor.alpha();
    aqr::flush_updates();
    app.paint();
    const auto strip = find_node(node_of(editor), "alpha_strip");
    CHECK(strip != nullptr);
    CHECK(find_node(node_of(editor), "text_input")->describe() == R"(text_input("#ff000080"))");
    CHECK(editor.describe().contains(R"(number_input("128", prefix "A"))"));
    const auto area = strip->bounds();
    drag(app, middle(area), {area.x - 10, area.y});
    CHECK(value() == aqr::rgb(0xff0000).with_alpha(0));
    app.key(aqr::key::end);
    CHECK(value() == aqr::rgb(0xff0000).with_alpha(1));
    editor.alpha(false);
    editor.set(aqr::rgb(0x00ff00).with_alpha(0.25f));
    CHECK(value() == aqr::rgb(0x00ff00));
}

TEST_CASE("fields.color_editor_palette") {
    aqr::signal value = aqr::rgb(0x00ff00);
    const auto editor = aqr::color_editor(value).palette({aqr::rgb(0xff0000), aqr::rgb(0x00ff00), aqr::rgb(0x0000ff)}).style([]() {
        return aqr::color_editor_style{.spectrum_height = 40};
    });
    fixture app{aqr::column(editor)};
    const auto host = find_node(node_of(editor), "color_palette");
    auto* const palette = host ? dynamic_cast<aqr::detail::color_palette_node*>(aqr::detail::widget_node_access::client(*host)) : nullptr;
    CHECK(palette != nullptr);

    if (!palette) {
        return;
    }

    CHECK(palette->describe() == "color_palette(3)");
    CHECK(palette->selected() == 1u);
    app.click(middle(palette->swatch(2)));
    aqr::flush_updates();
    CHECK(value() == aqr::rgb(0x0000ff));
    CHECK(palette->selected() == 2u);
    host->focus();
    app.key(aqr::key::left);
    CHECK(value() == aqr::rgb(0x00ff00));
    app.key(aqr::key::home);
    app.key(aqr::key::left);
    CHECK(value() == aqr::rgb(0xff0000));
    value.set(aqr::rgb(0x123456));
    aqr::flush_updates();
    CHECK(!palette->selected());
    app.key(aqr::key::right);
    CHECK(value() == aqr::rgb(0x00ff00));
    editor.palette({});
    aqr::flush_updates();
    CHECK(!find_node(node_of(editor), "color_palette"));
}

TEST_CASE("fields.color_editor_dynamic_options") {
    aqr::signal value = aqr::rgb(0x00ff00);
    aqr::signal recent = std::vector{aqr::rgb(0xff0000)};
    aqr::signal with_alpha = false;
    const auto editor = aqr::color_editor(value).palette(recent).alpha(with_alpha);
    fixture app{aqr::column(editor)};
    const auto palette = [&] { return find_node(node_of(editor), "color_palette"); };
    CHECK((palette() && palette()->describe() == "color_palette(1)" && !find_node(node_of(editor), "alpha_strip")));

    recent.set({aqr::rgb(0xff0000), aqr::rgb(0x00ff00)});
    with_alpha.set(true);
    aqr::flush_updates();
    app.paint();
    CHECK((palette() && palette()->describe() == "color_palette(2)" && find_node(node_of(editor), "alpha_strip")));

    recent.set({});
    aqr::flush_updates();
    CHECK(!palette());

    aqr::signal faded = aqr::rgb(0x00ff00).with_alpha(0.5f);
    const auto picker = aqr::color_picker(faded).palette([=] { return recent(); }).alpha(with_alpha);
    aqr::flush_updates();
    CHECK(picker.describe() == R"(color_picker("#00ff0080"))");
    with_alpha.set(false);
    aqr::flush_updates();
    CHECK(picker.describe() == R"(color_picker("#00ff00"))");
}

TEST_CASE("fields.color_picker_field") {
    aqr::signal value = aqr::rgb(0x2f6fed);
    std::vector<aqr::color> changes;
    const auto field = aqr::color_picker(value).on_change([&](aqr::color next) { changes.push_back(next); });
    fixture app{aqr::column(field, aqr::button("Other"))};
    CHECK(field.describe() == R"(color_picker("#2f6fed"))");
    app.key(aqr::key::tab);
    app.type("#abc");
    CHECK(!field.invalid());
    app.key(aqr::key::backspace);
    CHECK(field.invalid());
    app.key(aqr::key::enter);
    CHECK(field.text() == "#ab");
    CHECK(value() == aqr::rgb(0x2f6fed));
    app.type("c");
    app.key(aqr::key::enter);
    CHECK(value() == aqr::rgb(0xaabbcc));
    CHECK(field.text() == "#aabbcc");
    CHECK(!field.invalid());
    CHECK(changes.size() == 1);
    CHECK(app.key(aqr::key::down));
    CHECK(field.is_open());

    aqr::element content = node_of(field)->popup()->content;
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(content.describe().starts_with("color_editor(#aabbcc)"));
    field.popup_editor().set(aqr::rgb(0x112233));
    aqr::flush_updates();
    CHECK(value() == aqr::rgb(0x112233));
    CHECK(field.text() == "#112233");
    CHECK(changes.size() == 2);
    const auto size = content.measure(1);
    CHECK(size.width == aqr::color_editor_style{}.width + 16);
    aqr::detail::element_access::unmount(content);

    field.alpha();
    value.set(aqr::rgb(0x112233).with_alpha(0));
    aqr::flush_updates();
    CHECK(field.text() == "#11223300");
    field.disabled(true);
    aqr::flush_updates();
    CHECK(field.describe() == R"(color_picker("#11223300", disabled))");
    field.set_open(false);
    field.set_open(true);
    CHECK(!field.is_open());
}

class color_portal final : public aqr::detail::file_dialog_backend {
public:
    std::optional<aqr::color> picked;
    int picks = 0;
    std::string title;

    std::optional<aqr::wait_source> source() const override { return std::nullopt; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }
    void dispatch() override {}
    std::unique_ptr<aqr::detail::file_dialog_request> show(aqr::native_window_token, aqr::detail::file_dialog_options, std::function<void(aqr::file_dialog_result)>) override {
        return nullptr;
    }
    void pick_color(aqr::native_window_token, aqr::pick_color_options options, std::function<void(aqr::pick_color_result)> on_result) override {
        ++picks;
        title = options.title;
        on_result(picked);
    }
    void query_color_picking(std::function<void(bool)> on_result) override { on_result(true); }
};

TEST_CASE("fields.color_editor_eyedropper") {
    {
        aqr::signal value = aqr::rgb(0xff0000);
        const auto editor = aqr::color_editor(value);
        fixture app{aqr::column(editor)};
        CHECK(!aqr::can_pick_color());
        CHECK(!find_node(node_of(editor), "button"));
        bool unavailable = false;
        aqr::pick_color({}, [&](const aqr::pick_color_result& result) { unavailable = !result && result.error() == aqr::pick_color_error::unavailable; });
        CHECK(unavailable);
    }
    aqr::detail::file_dialog_scope portal{[] { return aqr::native_window_token(); }};
    auto backend = std::make_unique<color_portal>();
    auto& fake = *backend;
    aqr::detail::file_dialogs().backend = std::move(backend);
    aqr::signal value = aqr::rgb(0xff0000).with_alpha(0.5f);
    const auto editor = aqr::color_editor(value).alpha();
    fixture app{aqr::column(editor)};
    aqr::flush_updates();
    app.paint();
    CHECK(aqr::can_pick_color());
    const auto button = find_node(node_of(editor), "button");
    CHECK(button != nullptr);

    if (!button) {
        return;
    }

    fake.picked = aqr::rgb(0x00ff00);
    app.click(middle(button->bounds()));
    aqr::flush_updates();
    CHECK(fake.picks == 1);
    CHECK(value() == aqr::rgb(0x00ff00).with_alpha(0.5f));
    fake.picked.reset();
    app.click(middle(button->bounds()));
    aqr::flush_updates();
    CHECK(fake.picks == 2);
    CHECK(value() == aqr::rgb(0x00ff00).with_alpha(0.5f));

    const auto previous_language = aqr::language();
    aqr::set_language("fr-FR");
    const auto localized = aqr::color_editor(aqr::rgb(0xff0000));
    aqr::signal wording = aqr::translation_overrides{};
    fixture paris{aqr::window(aqr::column(localized)).padding(aqr::insets{}).translation_overrides(aqr::read_only_signal(wording))};
    const auto picker = find_node(node_of(localized), "button");
    CHECK((picker && picker->tooltip() && picker->tooltip()->text() == "Choisir une couleur \u00e0 l\u2019\u00e9cran"));

    if (!picker) {
        aqr::set_language(previous_language);
        return;
    }

    paris.click(middle(picker->bounds()));
    aqr::flush_updates();
    CHECK(fake.title == "Choisir une couleur \u00e0 l\u2019\u00e9cran");
    wording.set({{"pick_color_description", "Pick a color from the screen", "Sample the screen"}});
    aqr::flush_updates();
    CHECK((picker->tooltip() && picker->tooltip()->text() == "Sample the screen"));
    paris.click(middle(picker->bounds()));
    aqr::flush_updates();
    CHECK(fake.title == "Sample the screen");
    aqr::set_language(previous_language);
    aqr::flush_updates();
}

template <class Field>
void destroy_while_focused(Field field) {
    {
        fixture app{aqr::column({field})};
        app.key(aqr::key::tab);
        CHECK(field.template widget_node_as<aqr::detail::field_node>()->editor_focused());
    }
}

TEST_CASE("fields.fields_destroyed_with_focus") {
    destroy_while_focused(aqr::combobox(std::string("Oslo"), std::vector<std::string>{"Oslo", "Rome"}, [](const std::string& name) { return name; }).search([](std::string_view text, const std::string& name) { return name.contains(text); }));
    destroy_while_focused(aqr::number_input(5));
    destroy_while_focused(aqr::date_picker(std::optional<std::chrono::year_month_day>{}));
    destroy_while_focused(aqr::color_picker(aqr::rgb(0x336699)));
}
