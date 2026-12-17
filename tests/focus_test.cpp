#include <catch2/catch_test_macros.hpp>

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
#include "widgets_helpers.hpp"

constexpr aqr::color ring_color = aqr::rgb(0xff00ff);

struct focus_fixture {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;

    explicit focus_fixture(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) { paint(); }

    aqr::canvas paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
        return frame;
    }

    bool key(aqr::key value, aqr::key_modifiers modifiers = {}, aqr::key_event_type type = aqr::key_event_type::press) {
        return aqr::detail::dispatch_key(shown.content(), {.type = type, .key = value, .modifiers = modifiers, .text = {}});
    }

    void click(aqr::point position) {
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::left});
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::left});
    }
};

aqr::point focus_center(const aqr::element& value) {
    const auto bounds = node_of(value)->bounds();
    return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
}

std::size_t count_ring(const aqr::canvas& frame) {
    return static_cast<std::size_t>(std::ranges::count_if(frame.instances(), [](const auto& instance) {
        return instance.color[0] == ring_color.r && instance.color[1] == ring_color.g && instance.color[2] == ring_color.b;
    }));
}

TEST_CASE("focus.button_click_on_press") {
    int clicks = 0;
    const auto button = aqr::button("Menu").click_on_press().on_click([&] { ++clicks; });
    focus_fixture app{aqr::column(button)};
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = focus_center(button), .button = aqr::mouse_button::left});
    CHECK(clicks == 1);
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = focus_center(button), .button = aqr::mouse_button::left});
    CHECK(clicks == 1);
    app.key(aqr::key::tab);
    app.key(aqr::key::space);
    CHECK(clicks == 2);
    button.click_on_press(false);
    app.click(focus_center(button));
    CHECK(clicks == 3);
}

TEST_CASE("focus.button_keys") {
    int clicks = 0;
    const auto button = aqr::button("Go").on_click([&] { ++clicks; });
    focus_fixture app{aqr::column(button)};
    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::space));
    CHECK(app.key(aqr::key::enter));
    CHECK(clicks == 2);
    CHECK(!app.key(aqr::key::space, {}, aqr::key_event_type::repeat));
    CHECK(!app.key(aqr::key::enter, {.control = true}));
    CHECK(!app.key(aqr::key::a));
    CHECK(clicks == 2);
}

TEST_CASE("focus.checkbox_keys") {
    aqr::signal checked = false;
    const auto box = aqr::checkbox(checked);
    focus_fixture app{aqr::column(box)};
    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::space));
    CHECK(checked());
    CHECK(!app.key(aqr::key::enter));
    CHECK(checked());
}

TEST_CASE("focus.toggle_switch_keys") {
    aqr::signal on = false;
    const auto control = aqr::toggle_switch(on);
    focus_fixture app{aqr::column(control)};
    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::space));
    CHECK(on());
    CHECK(!app.key(aqr::key::enter));
    CHECK(on());
}

TEST_CASE("focus.radio_group_keys") {
    aqr::signal choice = 2;
    std::vector<int> changes;
    const auto before = aqr::button("Before");
    const auto group = aqr::radio_group(choice, aqr::radio_option(1), aqr::radio_option(2), aqr::radio_option(3), aqr::radio_option(4).disabled(true))
                           .on_change([&](const int& value) { changes.push_back(value); })
                           .style(aqr::radio_style{.focus_ring = {.stroke = ring_color}});
    const auto after = aqr::button("After");
    focus_fixture app{aqr::column(before, group, after)};
    const auto& options = *group.widget_node_as<aqr::detail::radio_group_node>();
    const auto focused = [&](std::size_t index) { return options.option(index).has_focus(); };

    app.key(aqr::key::tab);
    app.key(aqr::key::tab);
    CHECK(focused(1));
    CHECK(count_ring(app.paint()) == 1);

    CHECK(app.key(aqr::key::down));
    CHECK(choice() == 3);
    CHECK(focused(2));
    app.key(aqr::key::right);
    CHECK(choice() == 1);
    CHECK(focused(0));
    app.key(aqr::key::up);
    CHECK(choice() == 3);
    app.key(aqr::key::left);
    CHECK(choice() == 2);
    CHECK(focused(1));
    CHECK((changes == std::vector{3, 1, 3, 2}));
    CHECK(!app.key(aqr::key::down, {.control = true}));
    CHECK(choice() == 2);

    app.key(aqr::key::tab);
    CHECK(node_of(after)->has_focus());
    app.key(aqr::key::tab, {.shift = true});
    CHECK(focused(1));

    choice.set(9);
    aqr::flush_updates();
    app.key(aqr::key::tab, {.shift = true});
    app.key(aqr::key::tab);
    CHECK(focused(0));
    CHECK(app.key(aqr::key::space));
    CHECK(choice() == 1);
}

TEST_CASE("focus.radio_group_dynamic_keys") {
    aqr::signal choice = 2;
    aqr::signal values = std::vector{1, 2, 3};
    const auto group = aqr::radio_group(choice, values);
    const auto after = aqr::button("After");
    focus_fixture app{aqr::column(group, after)};
    const auto focused = [&](int value) {
        const auto current = group.options();
        const auto found = std::ranges::find_if(current, [&](const auto& option) { return option.value() == value; });
        return found != current.end() && node_of(*found)->has_focus();
    };

    app.key(aqr::key::tab);
    CHECK(focused(2));
    values.set({0, 2, 5});
    aqr::flush_updates();
    CHECK(focused(2));
    CHECK(app.key(aqr::key::down));
    CHECK(choice() == 5);
    CHECK(focused(5));

    values.set({0, 2});
    aqr::flush_updates();
    CHECK(!focused(5));
    CHECK(std::ranges::none_of(group.options(), [](const auto& option) { return node_of(option)->has_focus(); }));
    app.key(aqr::key::tab);
    CHECK(focused(0));
}

TEST_CASE("focus.standalone_radio_keys") {
    aqr::signal choice = 1;
    const auto first = aqr::radio_option(choice, 1);
    const auto second = aqr::radio_option(choice, 2);
    focus_fixture app{aqr::column(first, second)};
    app.key(aqr::key::tab);
    CHECK(node_of(first)->has_focus());
    app.key(aqr::key::tab);
    CHECK(node_of(second)->has_focus());
    CHECK(app.key(aqr::key::space));
    CHECK(choice() == 2);
    CHECK(!app.key(aqr::key::up));
    CHECK(node_of(second)->has_focus());
    CHECK(choice() == 2);
}

TEST_CASE("focus.tabs_keys") {
    aqr::signal<std::size_t> selected = 1;
    std::vector<std::size_t> changes;
    const auto before = aqr::button("Before");
    const auto inside = aqr::button("Inside");
    const auto page = [] { return aqr::label("Page"); };
    const auto root = aqr::tabs(selected, aqr::tab("One", page), aqr::tab("Two", page), aqr::tab("Three", page).disabled(true), aqr::tab("Four", [=] { return aqr::column(inside); }))
                          .on_change([&](std::size_t index) { changes.push_back(index); })
                          .style(aqr::tabs_style{.focus_ring = {.stroke = ring_color}});
    focus_fixture app{aqr::column(before, root)};
    const auto focused = [&](std::size_t index) { return node_of(root.items()[index])->has_focus(); };

    app.key(aqr::key::tab);
    app.key(aqr::key::tab);
    CHECK(focused(1));
    CHECK(count_ring(app.paint()) == 1);

    CHECK(app.key(aqr::key::right));
    CHECK(selected() == 3);
    CHECK(focused(3));
    app.key(aqr::key::right);
    CHECK(selected() == 0);
    CHECK(focused(0));
    app.key(aqr::key::left);
    CHECK(selected() == 3);
    app.key(aqr::key::home);
    CHECK(selected() == 0);
    CHECK(focused(0));
    app.key(aqr::key::end);
    CHECK(selected() == 3);
    CHECK(focused(3));
    CHECK((changes == std::vector<std::size_t>{3, 0, 3, 0, 3}));
    CHECK(!app.key(aqr::key::down));
    CHECK(!app.key(aqr::key::right, {.control = true}));

    aqr::flush_updates();
    app.paint();
    app.key(aqr::key::tab);
    CHECK(node_of(inside)->has_focus());

    selected.set(0);
    aqr::flush_updates();
    CHECK(focused(0));
    app.paint();
    app.key(aqr::key::tab);
    CHECK(node_of(before)->has_focus());

    node_of(root.items()[1])->focus();
    CHECK(app.key(aqr::key::enter));
    CHECK(selected() == 1);
    node_of(root.items()[0])->focus();
    CHECK(app.key(aqr::key::space));
    CHECK(selected() == 0);
}

TEST_CASE("focus.keyed_tabs_delete") {
    aqr::signal docs = std::vector<int>{1, 2, 3};
    aqr::signal<std::optional<int>> selected(2);
    const auto root =
        aqr::keyed_tabs(
            selected,
            docs,
            [](int id) { return id; },
            [](aqr::signal<int> id) {
                return aqr::tab(std::format("Tab {}", id()), [] { return aqr::label("Page"); }).closable([=] { return id() != 1; });
            }
        ).on_close([=](int id) { docs.update([&](std::vector<int>& values) { std::erase(values, id); }); });
    focus_fixture app{aqr::column(root)};
    const auto& bar = root.widget_node_as<aqr::detail::tabs_node>()->tab_bar();

    app.key(aqr::key::tab);
    CHECK(bar.tab(1).has_focus());
    CHECK(app.key(aqr::key::del));
    aqr::flush_updates();
    CHECK(selected() == 3);
    CHECK(bar.children().size() == 2);
    CHECK(bar.tab(1).has_focus());

    app.key(aqr::key::left);
    CHECK(selected() == 1);
    CHECK(bar.tab(0).has_focus());
    CHECK(!app.key(aqr::key::del));
    CHECK(bar.children().size() == 2);
}

TEST_CASE("focus.slider_keys") {
    aqr::signal value = 5;
    std::vector<int> changes;
    const auto slider = aqr::slider(value, 0, 10).on_change([&](int next) { changes.push_back(next); });
    focus_fixture app{aqr::column(slider)};
    app.key(aqr::key::tab);
    CHECK(app.key(aqr::key::right));
    CHECK(value() == 6);
    app.key(aqr::key::down);
    app.key(aqr::key::down);
    CHECK(value() == 4);
    app.key(aqr::key::end);
    CHECK(value() == 10);
    CHECK(app.key(aqr::key::up));
    CHECK(value() == 10);
    app.key(aqr::key::page_down);
    CHECK(value() == 0);
    CHECK((changes == std::vector{6, 5, 4, 10, 0}));

    aqr::signal stepped = 0.0;
    const auto steps = aqr::slider(stepped, 0.0, 1.0).steps(4);
    focus_fixture other{aqr::column(steps)};
    other.key(aqr::key::tab);
    other.key(aqr::key::right);
    CHECK(stepped() == 0.25);
    aqr::signal fine = 0.0;
    const auto smooth = aqr::slider(fine, 0.0, 2.0);
    focus_fixture third{aqr::column(smooth)};
    third.key(aqr::key::tab);
    third.key(aqr::key::right);
    CHECK(std::abs(fine() - 0.02) < 1e-9);
}

TEST_CASE("focus.focus_ring_follows_keyboard") {
    const auto ring = aqr::focus_ring_style{.stroke = ring_color};
    const auto button = aqr::button("Go").style(aqr::button_style{.focus_ring = ring});
    const auto box = aqr::checkbox(false).style(aqr::checkbox_style{.focus_ring = ring});
    const auto slider = aqr::slider(1, 0, 2).style(aqr::slider_style{.focus_ring = ring});
    focus_fixture app{aqr::column(button, box, slider)};
    CHECK(count_ring(app.paint()) == 0);

    app.click(focus_center(button));
    CHECK(node_of(button)->has_focus());
    CHECK(!node_of(button)->focus_visible());
    CHECK(count_ring(app.paint()) == 0);

    app.key(aqr::key::a);
    CHECK(node_of(button)->focus_visible());
    CHECK(count_ring(app.paint()) == 1);
    app.key(aqr::key::tab);
    CHECK(node_of(box)->focus_visible());
    CHECK(count_ring(app.paint()) == 1);
    app.key(aqr::key::tab);
    CHECK(node_of(slider)->focus_visible());
    CHECK(count_ring(app.paint()) == 1);

    app.click(focus_center(button));
    CHECK(count_ring(app.paint()) == 0);
    aqr::detail::set_window_focus(app.shown.content(), false);
    CHECK(!node_of(button)->has_focus());
}

TEST_CASE("focus.keys_bubble_to_scroll_view") {
    std::vector<aqr::element> rows;

    for (int index = 0; index < 20; ++index) {
        rows.push_back(aqr::button(std::format("Row {}", index)));
    }

    const auto view = aqr::scroll_view(aqr::column(rows)).size(aqr::size{200, 100});
    focus_fixture app{aqr::column(view)};
    app.key(aqr::key::tab);
    CHECK(node_of(rows.front())->has_focus());
    CHECK(app.key(aqr::key::down));
    CHECK(view.offset() == aqr::default_theme().scroll_line_step);
    app.paint();
    app.key(aqr::key::page_down);
    CHECK(view.offset() > aqr::default_theme().scroll_line_step);
    app.paint();
    app.key(aqr::key::end);
    app.paint();
    const float bottom = view.offset();
    CHECK(bottom > 0);
    CHECK(!app.key(aqr::key::end));
    app.key(aqr::key::home);
    CHECK(view.offset() == 0);

    focus_fixture unfocused{view};
    CHECK(unfocused.key(aqr::key::page_down));
}

TEST_CASE("focus.tab_scrolls_into_view") {
    std::vector<aqr::element> rows;

    for (int index = 0; index < 20; ++index) {
        rows.push_back(aqr::button(std::format("Row {}", index)));
    }

    const auto inner = aqr::scroll_view(aqr::column(rows)).size(aqr::size{200, 100});
    const auto outer = aqr::scroll_view(aqr::column(aqr::draw(aqr::size{100, 300}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}), inner)).size(aqr::size{250, 150});
    focus_fixture app{outer};

    for (int index = 0; index < 8; ++index) {
        app.key(aqr::key::tab);
        app.paint();
    }

    CHECK(node_of(rows[7])->has_focus());
    const auto focused = node_of(rows[7])->bounds();
    const auto viewport = node_of(outer)->bounds();
    CHECK(focused.y >= viewport.y);
    CHECK(focused.y + focused.height <= viewport.y + viewport.height);
    CHECK(inner.offset() > 0);
    CHECK(outer.offset() > 0);

    for (int index = 0; index < 7; ++index) {
        app.key(aqr::key::tab, {.shift = true});
        app.paint();
    }

    CHECK(node_of(rows[0])->has_focus());
    CHECK(inner.offset() == 0);
}

TEST_CASE("focus.send_key_reports_use") {
    const auto first = aqr::button("First");
    const auto second = aqr::button("Second");
    focus_fixture app{aqr::column({first, second})};
    const auto send = [&](aqr::key value) {
        return aqr::detail::send_key(app.shown.content(), {.type = aqr::key_event_type::press, .key = value, .modifiers = {}, .text = {}});
    };
    aqr::detail::focus_first(app.shown.content());
    CHECK(node_of(first)->has_focus());
    auto result = send(aqr::key::escape);
    CHECK(!result.used);
    CHECK(result.changed);
    result = send(aqr::key::escape);
    CHECK(!result.used);
    CHECK(!result.changed);
    CHECK(send(aqr::key::tab).used);
    CHECK(node_of(second)->has_focus());
    CHECK(send(aqr::key::space).used);
}

TEST_CASE("focus.disabled_container") {
    aqr::signal off = false;
    aqr::signal checked = false;
    int clicks = 0;
    const auto first = aqr::button("First");
    const auto inner = aqr::button("Inner").on_click([&] { ++clicks; });
    const auto box = aqr::checkbox(checked);
    const auto field = aqr::text_input("text");
    const auto group = aqr::column(inner, box, field).disabled([=] { return off(); });
    const auto last = aqr::button("Last");
    focus_fixture app{aqr::column(first, group, last)};
    app.click(focus_center(field));
    CHECK(node_of(field)->has_focus());
    off.set(true);
    aqr::flush_updates();
    CHECK(!node_of(field)->has_focus());
    CHECK(group.describe() == R"(column(0)[button("Inner", disabled), checkbox(false, disabled), text_input("text", disabled)])");
    app.key(aqr::key::tab);
    CHECK(node_of(first)->has_focus());
    app.key(aqr::key::tab);
    CHECK(node_of(last)->has_focus());
    app.click(focus_center(inner));
    app.click(focus_center(box));
    inner.click();
    field.focus();
    CHECK(clicks == 0);
    CHECK(!checked());
    CHECK(!node_of(field)->has_focus());
    off.set(false);
    aqr::flush_updates();
    app.click(focus_center(inner));
    app.click(focus_center(box));
    CHECK(clicks == 1);
    CHECK(checked());
    app.key(aqr::key::tab);
    CHECK(node_of(field)->has_focus());
}

TEST_CASE("focus.inert_container") {
    aqr::signal blocked = false;
    aqr::signal checked = false;
    int clicks = 0;
    const auto first = aqr::button("First");
    const auto inner = aqr::button("Inner").on_click([&] { ++clicks; });
    const auto box = aqr::checkbox(checked);
    const auto field = aqr::text_input("text");
    const auto group = aqr::column(inner, box, field).inert([=] { return blocked(); });
    const auto last = aqr::button("Last");
    focus_fixture app{aqr::column(first, group, last)};
    app.click(focus_center(field));
    CHECK(node_of(field)->has_focus());
    blocked.set(true);
    aqr::flush_updates();
    CHECK(!node_of(field)->has_focus());
    CHECK(group.describe() == R"(column(0)[button("Inner"), checkbox(false), text_input("text")])");
    CHECK(node_of(inner)->inert());
    CHECK(!node_of(inner)->disabled());
    CHECK(app.shown.content().hit_test(focus_center(inner)) != node_of(inner));
    app.key(aqr::key::tab);
    CHECK(node_of(first)->has_focus());
    app.key(aqr::key::tab);
    CHECK(node_of(last)->has_focus());
    app.click(focus_center(inner));
    app.click(focus_center(box));
    field.focus();
    CHECK(clicks == 0);
    CHECK(!checked());
    CHECK(!node_of(field)->has_focus());
    blocked.set(false);
    aqr::flush_updates();
    app.click(focus_center(inner));
    app.click(focus_center(box));
    CHECK(clicks == 1);
    CHECK(checked());
    app.key(aqr::key::tab);
    CHECK(node_of(field)->has_focus());
}

TEST_CASE("focus.inert_skips_shortcuts") {
    aqr::signal blocked = true;
    int saved = 0;
    const auto inner = aqr::button("Inner").on_shortcut({.key = aqr::key::s, .modifiers = {.control = true}}, [&] { ++saved; });
    focus_fixture app{aqr::column(aqr::column(inner).inert([=] { return blocked(); }), aqr::button("Other"))};
    app.key(aqr::key::s, {.control = true});
    CHECK(saved == 0);
    blocked.set(false);
    aqr::flush_updates();
    app.key(aqr::key::s, {.control = true});
    CHECK(saved == 1);
}

TEST_CASE("focus.bounds_in") {
    const auto target = aqr::button("Target").width(40).height(20);
    const auto moved = aqr::layer(aqr::column(target)).translate(aqr::point{10, 20});
    const auto outer = aqr::column(aqr::button("Above").height(30), moved).padding(aqr::insets::uniform(5));
    const auto elsewhere = aqr::button("Elsewhere");
    focus_fixture app{aqr::column(outer, elsewhere).padding(aqr::insets{7, 0, 0, 0})};
    const auto bounds = target.bounds_in(outer);
    REQUIRE(bounds.has_value());
    CHECK(same_rect(*bounds, {5 + 10, 5 + 30 + 20, 40, 20}));
    const auto self = outer.bounds_in(outer);
    REQUIRE(self.has_value());
    CHECK(same_rect(*self, {0, 0, node_of(outer)->bounds().width, node_of(outer)->bounds().height}));
    CHECK(target.bounds_in(app.shown.content()).has_value());
    CHECK(!elsewhere.bounds_in(outer).has_value());
    CHECK(!aqr::button("Loose").bounds_in(outer).has_value());
}

TEST_CASE("focus.disabled_inherits") {
    aqr::signal off = true;
    const auto inner = aqr::button("Inner").disabled(false);
    const auto own = aqr::button("Own").disabled(true);
    const auto group = aqr::column(inner).disabled([=] { return off(); });
    focus_fixture app{aqr::column(group, own)};
    CHECK(node_of(inner)->disabled());
    CHECK(node_of(own)->disabled());
    off.set(false);
    aqr::flush_updates();
    CHECK(!node_of(inner)->disabled());
    CHECK(node_of(own)->disabled());
    group.disabled(true);
    aqr::flush_updates();
    CHECK(node_of(inner)->disabled());
    group.disabled(false);
    aqr::flush_updates();
    CHECK(!node_of(inner)->disabled());
}

TEST_CASE("focus.disabled_while_pressed") {
    aqr::signal off = false;
    int clicks = 0;
    const auto button = aqr::button("Go").on_click([&] { ++clicks; }).disabled([=] { return off(); });
    focus_fixture app{aqr::column(button)};
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = focus_center(button), .button = aqr::mouse_button::left});
    off.set(true);
    aqr::flush_updates();
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = focus_center(button), .button = aqr::mouse_button::left});
    CHECK(clicks == 0);
    const auto area = aqr::column(aqr::button("Inside")).context_menu(aqr::menu(aqr::menu_item("Inspect"))).disabled(true);
    focus_fixture menus{aqr::column(area)};
    menus.mouse.dispatch(menus.shown.content(), {.type = aqr::mouse_event_type::press, .position = focus_center(area), .button = aqr::mouse_button::right});
    CHECK(aqr::detail::open_popups(menus.shown.content()).empty());
}

TEST_CASE("focus.disabled_colors") {
    const aqr::color muted = aqr::rgb(0x00ffaa);
    const auto count = [&](const aqr::element& item) {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        item.paint(frame);
        return std::ranges::count_if(frame.instances(), [&](const auto& instance) {
            return instance.color[0] == muted.r && instance.color[1] == muted.g && instance.color[2] == muted.b;
        });
    };
    aqr::signal off = false;
    const auto button = aqr::button("Go").style(aqr::button_style{.disabled = muted});
    const auto box = aqr::checkbox(true).text("On").style(aqr::checkbox_style{.disabled = muted});
    const auto field = aqr::text_input("text").style(aqr::text_input_style{.disabled = muted});
    focus_fixture app{aqr::column(button, box, field).disabled([=] { return off(); })};
    CHECK(count(button) == 0);
    CHECK(count(box) == 0);
    CHECK(count(field) == 0);
    off.set(true);
    aqr::flush_updates();
    CHECK(count(button) > 0);
    CHECK(count(box) > 0);
    CHECK(count(field) > 0);
}

TEST_CASE("focus.style_follows_state") {
    std::vector<aqr::widget_state> seen;
    int plain_runs = 0;
    aqr::signal off = false;
    const auto stateful = aqr::button("Go");
    const auto state_source = stateful.observe_state();
    stateful.style([&, state_source] {
        seen.push_back(state_source());
        return aqr::button_style{};
    });
    const auto plain = aqr::button("Plain").style([&]() {
        ++plain_runs;
        return aqr::button_style{};
    });
    const auto group = aqr::column(stateful).disabled([=] { return off(); });
    focus_fixture app{aqr::column(group, plain)};
    CHECK((!seen.empty() && seen.back() == aqr::widget_state{}));
    const int plain_before = plain_runs;

    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::move, .position = focus_center(stateful)});
    aqr::flush_updates();
    CHECK(seen.back().hovered);
    CHECK(!seen.back().pressed);
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = focus_center(stateful), .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(seen.back().hovered);
    CHECK(seen.back().pressed);
    CHECK(seen.back().focused);
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = focus_center(stateful), .button = aqr::mouse_button::left});
    aqr::flush_updates();
    CHECK(!seen.back().pressed);
    CHECK(aqr::detail::element_access::node_of(group)->current_state().hovered);
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::move, .position = focus_center(plain)});
    aqr::flush_updates();
    CHECK(!seen.back().hovered);
    off.set(true);
    aqr::flush_updates();
    CHECK(seen.back().disabled);
    CHECK(!seen.back().focused);
    CHECK(plain_runs == plain_before);
}

TEST_CASE("focus.hidden_container") {
    aqr::signal shown = true;
    int clicks = 0;
    const auto first = aqr::button("First");
    const auto inner = aqr::button("Inner").on_click([&] { ++clicks; });
    const auto field = aqr::text_input("text");
    const auto group = aqr::column(inner, field).visible([=] { return shown(); });
    const auto last = aqr::button("Last");
    focus_fixture app{aqr::column(first, group, last)};
    const std::size_t drawn = app.paint().instances().size();
    const auto inner_bounds = node_of(inner)->bounds();
    const auto last_bounds = node_of(last)->bounds();
    app.click(focus_center(field));
    CHECK(node_of(field)->has_focus());
    shown.set(false);
    aqr::flush_updates();
    CHECK(!node_of(field)->has_focus());
    CHECK(node_of(inner)->hidden());
    CHECK(node_of(field)->hidden());
    CHECK(!node_of(last)->hidden());
    const std::size_t hidden_drawn = app.paint().instances().size();
    CHECK(hidden_drawn < drawn);
    CHECK(same_rect(node_of(inner)->bounds(), inner_bounds));
    CHECK(same_rect(node_of(last)->bounds(), last_bounds));
    app.key(aqr::key::tab);
    CHECK(node_of(first)->has_focus());
    app.key(aqr::key::tab);
    CHECK(node_of(last)->has_focus());
    app.click(focus_center(inner));
    field.focus();
    CHECK(clicks == 0);
    CHECK(!node_of(field)->has_focus());
    shown.set(true);
    aqr::flush_updates();
    CHECK(app.paint().instances().size() == drawn);
    app.click(focus_center(inner));
    CHECK(clicks == 1);
    const auto own = aqr::button("Own").visible(true);
    const auto outer = aqr::column(own).visible(false);
    focus_fixture nested{aqr::column(outer)};
    CHECK(node_of(own)->hidden());
}

std::shared_ptr<aqr::detail::node> focus_tooltip_owner(aqr::detail::keyboard_tooltip& tips, const focus_fixture& app) {
    tips.refresh(app.shown.content());
    const auto request = tips.tooltip();
    return request ? request->owner : nullptr;
}

void wait_for_tooltip() {
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + aqr::default_theme().tooltip_delay + std::chrono::milliseconds(1));
}

TEST_CASE("focus.keyboard_tooltip") {
    const auto save = aqr::button("Save").tooltip("Saves the file");
    const auto plain = aqr::button("Plain");
    const auto wifi = aqr::checkbox(false).text("Wi-Fi");
    const auto quiet = aqr::button("Quiet").tooltip("Hidden", false);
    focus_fixture app{aqr::column({save, plain, aqr::row(wifi).tooltip("Wireless network"), quiet})};
    aqr::detail::keyboard_tooltip tips;

    app.key(aqr::key::tab);
    CHECK(!focus_tooltip_owner(tips, app));
    wait_for_tooltip();
    CHECK(focus_tooltip_owner(tips, app) == node_of(save));
    const auto request = tips.tooltip();
    const auto bounds = node_of(save)->bounds();
    CHECK((request && request->position.x == bounds.x && request->position.y == bounds.y + bounds.height));

    CHECK(tips.dismiss());
    CHECK(!focus_tooltip_owner(tips, app));
    CHECK(!tips.dismiss());
    wait_for_tooltip();
    CHECK(!focus_tooltip_owner(tips, app));

    app.key(aqr::key::tab);
    tips.refresh(app.shown.content());
    wait_for_tooltip();
    CHECK(!focus_tooltip_owner(tips, app));
    app.key(aqr::key::tab);
    CHECK(!focus_tooltip_owner(tips, app));
    wait_for_tooltip();
    CHECK((focus_tooltip_owner(tips, app) && focus_tooltip_owner(tips, app) != node_of(wifi)));
    CHECK((focus_tooltip_owner(tips, app) && focus_tooltip_owner(tips, app)->tooltip()->text() == "Wireless network"));

    app.key(aqr::key::tab);
    tips.refresh(app.shown.content());
    wait_for_tooltip();
    CHECK(!focus_tooltip_owner(tips, app));

    app.key(aqr::key::tab);
    tips.refresh(app.shown.content());
    wait_for_tooltip();
    CHECK(focus_tooltip_owner(tips, app) == node_of(save));
    app.click(focus_center(save));
    CHECK(!focus_tooltip_owner(tips, app));
}

TEST_CASE("focus.opted_in_focus") {
    int activations = 0;
    const auto before = aqr::button("Before");
    const auto tile = aqr::label("Tile").focusable().on_activate([&] { ++activations; });
    focus_fixture app{aqr::column(before, tile)};
    const auto unfocused = app.paint().instances().size();

    app.key(aqr::key::tab);
    app.key(aqr::key::tab);
    CHECK(node_of(tile)->has_focus());
    CHECK(node_of(tile)->focus_visible());
    CHECK(app.paint().instances().size() > unfocused);
    CHECK(app.key(aqr::key::enter));
    CHECK(app.key(aqr::key::space));
    CHECK(activations == 2);
    CHECK((!app.key(aqr::key::enter, {.control = true}) && !app.key(aqr::key::space, {}, aqr::key_event_type::repeat)));
    CHECK(activations == 2);

    app.click(focus_center(before));
    CHECK(node_of(before)->has_focus());
    app.click(focus_center(tile));
    CHECK(node_of(tile)->has_focus());
    CHECK(activations == 2);
    tile.focusable(false);
    app.key(aqr::key::tab);
    CHECK(node_of(before)->has_focus());

    int card_activations = 0;
    const auto inner = aqr::label("Inner").focusable();
    const auto card = aqr::row(inner).on_activate([&] { ++card_activations; });
    focus_fixture nested{aqr::column(card)};
    nested.key(aqr::key::tab);
    CHECK(node_of(inner)->has_focus());
    CHECK(!nested.key(aqr::key::enter));
    CHECK(card_activations == 0);
}

TEST_CASE("focus.content_button_keys") {
    int clicks = 0;
    const auto card = aqr::button(aqr::row(aqr::label("Mountain Rally"), aqr::label("Europe")).spacing(10)).on_click([&] { ++clicks; });
    focus_fixture app{aqr::column(card)};
    app.key(aqr::key::tab);
    CHECK(node_of(card)->has_focus());
    CHECK(app.key(aqr::key::enter));
    CHECK(clicks == 1);
}

TEST_CASE("focus.explicit_false_disables_controls") {
    aqr::signal text = std::string();
    aqr::signal checked = false;
    aqr::signal value = 0.5f;
    const std::vector<aqr::widget> controls{
        aqr::button("Button"), aqr::text_input(text), aqr::checkbox(checked), aqr::slider(value, 0.0f, 1.0f), aqr::toggle_switch(checked)
    };

    for (const auto& control : controls) {
        CHECK(node_of(control)->focusable());
        control.focusable(false);
        CHECK_FALSE(node_of(control)->focusable());
        control.focusable(true);
        CHECK(node_of(control)->focusable());
    }

    const auto first = aqr::button("First").focusable(false);
    const auto next = aqr::button("Next");
    focus_fixture app{aqr::column(first, next)};
    app.key(aqr::key::tab);
    CHECK(node_of(next)->has_focus());
    next.focusable(false);
    CHECK_FALSE(node_of(next)->has_focus());
    app.click(focus_center(first));
    CHECK_FALSE(node_of(first)->has_focus());
    node_of(first)->focus();
    CHECK_FALSE(node_of(first)->has_focus());
    next.focusable(true);
    app.key(aqr::key::tab);
    CHECK(node_of(next)->has_focus());
}
