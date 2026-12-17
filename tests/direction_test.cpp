#include <catch2/catch_test_macros.hpp>

import aqr.widgets;
import aqr.controls;
import std;
import aqr.text;

#include "widgets_helpers.hpp"

namespace {

aqr::draw direction_box(float width, float height) {
    return aqr::draw(aqr::size{width, height}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {});
}

aqr::rect direction_bounds(const aqr::element& value) {
    return aqr::detail::element_access::node_of(value)->bounds();
}

struct direction_window {
    scoped_locale conventions{aqr::untracked(aqr::current_locale)};
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;
    aqr::size size;

    explicit direction_window(aqr::element content, aqr::size area = {200, 100})
        : shown(aqr::window(std::move(content)).padding(aqr::insets{})), size(area) {
        set(aqr::layout_direction::right_to_left);
    }

    void set(aqr::layout_direction direction) {
        auto changed = aqr::untracked(aqr::current_locale);
        changed.direction = direction;
        aqr::set_locale(std::move(changed));
        paint();
    }

    void paint() {
        aqr::flush_updates();
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, size, frame);
    }

    void send(aqr::mouse_event_type type, aqr::point position) {
        mouse.dispatch(shown.root(), {.type = type, .position = position, .button = aqr::mouse_button::left});
        paint();
    }

    bool key(aqr::key value) {
        const bool handled = aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = value, .modifiers = {}, .text = {}});
        paint();
        return handled;
    }
};

}

TEST_CASE("direction.layout_helpers") {
    const aqr::insets padding{1, 2, 3, 4};
    CHECK(same_rect(aqr::shrunk_by({0, 0, 100, 50}, padding, aqr::layout_direction::left_to_right), {1, 2, 96, 44}));
    CHECK(same_rect(aqr::shrunk_by({0, 0, 100, 50}, padding, aqr::layout_direction::right_to_left), {3, 2, 96, 44}));
    CHECK(same_rect(aqr::directed({10, 5, 20, 8}, {0, 0, 100, 50}, aqr::layout_direction::right_to_left), {70, 5, 20, 8}));
    CHECK(same_rect(aqr::directed({10, 5, 20, 8}, {0, 0, 100, 50}, aqr::layout_direction::left_to_right), {10, 5, 20, 8}));
    CHECK(aqr::directed(aqr::span{10, 20}, 100, aqr::layout_direction::right_to_left).start == 70);
    CHECK(aqr::directed_key(aqr::key::left, aqr::layout_direction::right_to_left) == aqr::key::right);
    CHECK(aqr::directed_key(aqr::key::right, aqr::layout_direction::right_to_left) == aqr::key::left);
    CHECK(aqr::directed_key(aqr::key::up, aqr::layout_direction::right_to_left) == aqr::key::up);
    CHECK(aqr::directed_key(aqr::key::left, aqr::layout_direction::left_to_right) == aqr::key::left);
}

TEST_CASE("direction.row_follows_locale") {
    const auto first = direction_box(20, 10);
    const auto second = direction_box(30, 10);
    direction_window app{aqr::row(first, second).spacing(10).padding(aqr::insets{5, 0, 0, 0})};
    CHECK(same_rect(direction_bounds(first), {175, 0, 20, 100}));
    CHECK(same_rect(direction_bounds(second), {135, 0, 30, 100}));

    app.set(aqr::layout_direction::left_to_right);
    CHECK(same_rect(direction_bounds(first), {5, 0, 20, 100}));
    CHECK(same_rect(direction_bounds(second), {35, 0, 30, 100}));
}

TEST_CASE("direction.margin_start") {
    const auto inner = direction_box(20, 10).margin(aqr::insets{8, 0, 0, 0});
    direction_window app{aqr::row(inner).alignment(aqr::main_alignment::start)};
    CHECK(same_rect(direction_bounds(inner), {172, 0, 20, 100}));
}

TEST_CASE("direction.column_cross_alignment") {
    const auto item = direction_box(20, 10);
    direction_window app{aqr::column(item).cross_alignment(aqr::cross_alignment::start)};
    CHECK(direction_bounds(item).x == 180);
}

TEST_CASE("direction.grid_flow_and_stack") {
    const auto cell = direction_box(20, 10);
    const auto other = direction_box(30, 10);
    direction_window grid{aqr::grid(aqr::grid_row(cell, other)).column_spacing(0)};
    CHECK(direction_bounds(cell).x > direction_bounds(other).x);

    const auto a = direction_box(40, 10);
    const auto b = direction_box(40, 10);
    direction_window flow{aqr::flow(a, b).spacing(0)};
    CHECK(direction_bounds(a).x == 160);
    CHECK(direction_bounds(b).x == 120);

    const auto placed = direction_box(20, 10);
    direction_window stack{aqr::stack(aqr::at(placed).x(10).y(5))};
    CHECK(direction_bounds(placed).x == 170);
}

TEST_CASE("direction.split_row") {
    const auto start = direction_box(50, 10).min_width(30);
    const auto end = direction_box(50, 10).min_width(40);
    aqr::signal<float> position = 80;
    direction_window app{aqr::split_row(start, end).position(position)};
    CHECK(direction_bounds(start).x == 120);
    CHECK(direction_bounds(start).width == 80);
    CHECK(direction_bounds(end).x == 0);

    const float divider = direction_bounds(start).x - 0.5f;
    app.send(aqr::mouse_event_type::press, {divider, 50});
    app.send(aqr::mouse_event_type::move, {divider - 20, 50});
    app.send(aqr::mouse_event_type::release, {divider - 20, 50});
    CHECK(position() == 100);

    app.key(aqr::key::tab);
    app.key(aqr::key::left);
    CHECK(position() == 110);
    app.key(aqr::key::right);
    app.key(aqr::key::right);
    CHECK(position() == 90);
}

TEST_CASE("direction.slider") {
    aqr::signal value = 5;
    const auto slider = aqr::slider(value, 0, 10).style(aqr::slider_style{.thumb_radius = 10}).min_width(120);
    direction_window app{aqr::column(slider).cross_alignment(aqr::cross_alignment::start)};
    const aqr::rect area = direction_bounds(slider);

    app.send(aqr::mouse_event_type::press, {area.x + area.width - 1, area.y + area.height / 2});
    app.send(aqr::mouse_event_type::release, {area.x + area.width - 1, area.y + area.height / 2});
    CHECK(value() == 0);

    app.send(aqr::mouse_event_type::press, {area.x + 1, area.y + area.height / 2});
    app.send(aqr::mouse_event_type::release, {area.x + 1, area.y + area.height / 2});
    CHECK(value() == 10);

    app.key(aqr::key::right);
    CHECK(value() == 9);
    app.key(aqr::key::left);
    CHECK(value() == 10);
}

TEST_CASE("direction.scroll_view") {
    const auto wide = direction_box(400, 50);
    const auto view = aqr::scroll_view(wide);
    direction_window app{view};
    auto& node = *view.widget_node_as<aqr::scroll_node>();
    CHECK(node.offset().x == 0);
    CHECK(direction_bounds(wide).x + direction_bounds(wide).width == node.viewport().x + node.viewport().width);

    node.set_offset({100, 0});
    app.paint();
    CHECK(direction_bounds(wide).x + direction_bounds(wide).width == node.viewport().x + node.viewport().width + 100);
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::scroll, .position = {100, 20}, .scroll = {30, 0}});
    CHECK(node.offset().x == 70);
}

TEST_CASE("direction.toggle_switch") {
    aqr::signal on = false;
    const auto toggle = aqr::toggle_switch(on);
    direction_window app{aqr::column(toggle).cross_alignment(aqr::cross_alignment::stretch)};
    const aqr::rect area = direction_bounds(toggle);

    const float middle = area.y + area.height / 2;
    app.send(aqr::mouse_event_type::press, {area.x + area.width - 2, middle});
    app.send(aqr::mouse_event_type::move, {area.x + area.width - 120, middle});
    app.send(aqr::mouse_event_type::release, {area.x + area.width - 120, middle});
    CHECK(on());
}

TEST_CASE("direction.text_fallback") {
    CHECK(aqr::detail::analyze_bidi("123", aqr::text_direction::automatic).base == 0);
    CHECK(aqr::detail::analyze_bidi("123", aqr::text_direction::automatic, aqr::text_direction::right_to_left).base == 1);
    CHECK(aqr::detail::analyze_bidi("abc", aqr::text_direction::automatic, aqr::text_direction::right_to_left).base == 0);
    CHECK(aqr::detail::analyze_bidi("", aqr::text_direction::automatic, aqr::text_direction::right_to_left).base == 1);
    const auto paragraphs = aqr::detail::analyze_bidi("12\nab", aqr::text_direction::automatic, aqr::text_direction::right_to_left);
    CHECK(paragraphs.base == 1);
    CHECK(paragraphs.levels.back() == 0);
    CHECK(aqr::text_fallback(aqr::layout_direction::right_to_left) == aqr::text_direction::right_to_left);
}

namespace {

struct direction_menu {
    scoped_locale conventions;
    aqr::element content;

    direction_menu(aqr::element menu, aqr::locale locale) : conventions(std::move(locale)), content(std::move(menu)) {
        aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
        aqr::detail::element_access::updates(content)->close_popups = [] {};
        aqr::detail::focus_first(content);
        aqr::flush_updates();
        const auto size = content.measure(1);
        content.arrange({0, 0, size.width, size.height});
    }

    ~direction_menu() { aqr::detail::element_access::unmount(content); }
    direction_menu(const direction_menu&) = delete;
    direction_menu& operator=(const direction_menu&) = delete;

    bool key(aqr::key value) {
        const bool used = aqr::detail::dispatch_key(content, {.type = aqr::key_event_type::press, .key = value, .modifiers = {}, .text = {}});
        aqr::flush_updates();
        return used;
    }
};

aqr::locale right_to_left_locale() {
    aqr::locale value;
    value.direction = aqr::layout_direction::right_to_left;
    return value;
}

}

TEST_CASE("direction.submenu_keys") {
    const auto locale = right_to_left_locale();
    const auto recent = aqr::submenu("Recent", aqr::menu_item("notes.txt"));
    direction_menu popup{aqr::menu(recent, aqr::menu_item("Quit")), locale};
    popup.key(aqr::key::right);
    CHECK(!recent.is_open());
    CHECK(popup.key(aqr::key::left));
    CHECK(recent.is_open());

    const auto shown = aqr::detail::open_popups(popup.content);
    REQUIRE(shown.size() == 1);
    CHECK(shown.front().source->side == aqr::popup_side::end);
    direction_menu inner{shown.front().source->content, locale};
    CHECK(inner.key(aqr::key::right));
    CHECK(!recent.is_open());
}

TEST_CASE("direction.radio_keys") {
    aqr::signal choice = 1;
    const auto group = aqr::radio_group(choice, std::vector{1, 2, 3});
    direction_window app{aqr::column(group)};
    app.key(aqr::key::tab);
    app.key(aqr::key::left);
    CHECK(choice() == 2);
    app.key(aqr::key::right);
    CHECK(choice() == 1);
}
