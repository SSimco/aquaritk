#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
#include "widgets_helpers.hpp"

struct input_fixture {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;
    aqr::detail::touch_dispatcher touch{[this](const aqr::mouse_event& event) { mouse.dispatch(shown.root(), event); }};

    explicit input_fixture(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) { paint(); }

    void paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
    }

    bool send(aqr::mouse_event_type type, aqr::point position, aqr::mouse_button button = aqr::mouse_button::none) {
        const bool changed = mouse.dispatch(shown.root(), {.type = type, .position = position, .button = button});
        aqr::flush_updates();
        return changed;
    }

    void click(aqr::point position, aqr::mouse_button button = aqr::mouse_button::left) {
        send(aqr::mouse_event_type::press, position, button);
        send(aqr::mouse_event_type::release, position, button);
    }

    bool key(aqr::key value, aqr::key_modifiers modifiers = {}) {
        const bool used = aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = value, .modifiers = modifiers, .text = {}});
        aqr::flush_updates();
        return used;
    }

    bool touched(aqr::touch_event_type type, aqr::point position, std::int32_t id = 1) {
        const bool used = touch.dispatch(shown.root(), aqr::touch_event{.type = type, .id = id, .position = position});
        aqr::flush_updates();
        return used;
    }

    bool swiped(aqr::gesture_phase phase, aqr::point position, aqr::point translation = {}) {
        const bool used = touch.dispatch(shown.root(), aqr::pan_event{.phase = phase, .position = position, .delta = {}, .translation = translation, .fingers = 3});
        aqr::flush_updates();
        return used;
    }
};

aqr::rect input_bounds_of(const aqr::element& value) {
    return node_of(value)->bounds();
}

aqr::point center(const aqr::element& value) {
    const auto bounds = input_bounds_of(value);
    return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
}

template <class Event>
struct recorder {
    std::vector<Event> events;
    bool result = false;

    std::function<bool(const Event&)> handler() {
        return [this](const Event& event) {
            events.push_back(event);
            return result;
        };
    }

    template <class Type>
    std::size_t count(Type type) const {
        return static_cast<std::size_t>(std::ranges::count_if(events, [type](const Event& event) {
            if constexpr (std::same_as<Event, aqr::mouse_event>) {
                return event.type == type;
            } else if constexpr (std::same_as<Event, aqr::touch_event>) {
                return event.type == type;
            } else {
                return event.phase == type;
            }
        }));
    }
};

TEST_CASE("input.mouse_handler_takes_press") {
    recorder<aqr::mouse_event> seen;
    seen.result = true;
    const auto inner = aqr::label("Inside");
    const auto area = aqr::column(inner).padding(aqr::insets{10, 20, 10, 20}).on_mouse(seen.handler()).height(100);
    input_fixture app{aqr::column({aqr::label("Above").height(30), area})};
    const auto box = input_bounds_of(area);
    const aqr::point at = center(inner);
    app.send(aqr::mouse_event_type::press, at, aqr::mouse_button::left);
    CHECK(seen.count(aqr::mouse_event_type::press) == 1);
    const auto& press = seen.events.back();
    CHECK(press.position.x == at.x - box.x);
    CHECK(press.position.y == at.y - box.y);

    seen.result = false;
    app.send(aqr::mouse_event_type::move, {5, 5});
    CHECK(seen.events.back().type == aqr::mouse_event_type::move);
    app.send(aqr::mouse_event_type::release, {5, 5}, aqr::mouse_button::left);
    CHECK(seen.events.back().type == aqr::mouse_event_type::release);
    const auto after = seen.events.size();
    app.send(aqr::mouse_event_type::move, {5, 5});
    CHECK(seen.events.size() == after);
}

TEST_CASE("input.mouse_handler_runs_before_widget") {
    int clicks = 0;
    recorder<aqr::mouse_event> seen;
    const auto plain = aqr::button("Plain").on_click([&] { ++clicks; });
    const auto parent = aqr::row({plain}).on_mouse(seen.handler());
    input_fixture app{aqr::column({parent})};

    app.click(center(plain));
    CHECK(clicks == 1);
    CHECK(seen.count(aqr::mouse_event_type::press) == 0);

    int middle = 0;
    const auto taken = aqr::button("Taken").on_click([&] { ++clicks; }).on_mouse([&](const aqr::mouse_event& event) {
        if (event.type == aqr::mouse_event_type::press && event.button == aqr::mouse_button::middle) {
            ++middle;
            return true;
        }

        return event.type == aqr::mouse_event_type::press;
    });
    input_fixture second{aqr::column({taken})};
    second.click(center(taken), aqr::mouse_button::middle);
    CHECK(middle == 1);
    second.click(center(taken));
    CHECK(clicks == 1);
}

TEST_CASE("input.moves_and_releases_bubble") {
    recorder<aqr::mouse_event> seen;
    const auto inner = aqr::label("Inside");
    const auto area = aqr::column(inner).on_mouse(seen.handler());
    input_fixture app{aqr::column({area, aqr::label("Below")})};
    app.send(aqr::mouse_event_type::move, center(inner));
    CHECK(seen.count(aqr::mouse_event_type::move) == 1);
    app.send(aqr::mouse_event_type::press, center(inner), aqr::mouse_button::right);
    app.send(aqr::mouse_event_type::release, center(inner), aqr::mouse_button::right);
    CHECK(seen.count(aqr::mouse_event_type::press) == 1);
    CHECK(seen.count(aqr::mouse_event_type::release) == 1);

    recorder<aqr::mouse_event> outer;
    recorder<aqr::mouse_event> nested;
    nested.result = true;
    const auto deep = aqr::label("Deep");
    const auto layered = aqr::row({aqr::column({deep}).on_mouse(nested.handler())}).on_mouse(outer.handler());
    input_fixture second{aqr::column({layered})};
    second.send(aqr::mouse_event_type::move, center(deep));
    CHECK(nested.count(aqr::mouse_event_type::move) == 1);
    CHECK(outer.count(aqr::mouse_event_type::move) == 0);
}

TEST_CASE("input.enter_and_leave_follow_children") {
    recorder<aqr::mouse_event> seen;
    const auto first = aqr::label("First").height(20);
    const auto second = aqr::label("Second").height(20);
    const auto area = aqr::column({first, second}).on_mouse(seen.handler()).height(40);
    const auto below = aqr::label("Below");
    input_fixture app{aqr::column({area, below})};
    app.send(aqr::mouse_event_type::move, center(first));
    CHECK(seen.count(aqr::mouse_event_type::enter) == 1);
    CHECK(node_of(area)->current_state().hovered);
    app.send(aqr::mouse_event_type::move, center(second));
    CHECK(seen.count(aqr::mouse_event_type::enter) == 1);
    CHECK(seen.count(aqr::mouse_event_type::leave) == 0);
    app.send(aqr::mouse_event_type::move, center(below));
    CHECK(seen.count(aqr::mouse_event_type::leave) == 1);
    CHECK(!node_of(area)->current_state().hovered);
    app.send(aqr::mouse_event_type::move, center(first));
    app.send(aqr::mouse_event_type::leave, center(first));
    CHECK(seen.count(aqr::mouse_event_type::enter) == 2);
    CHECK(seen.count(aqr::mouse_event_type::leave) == 2);
}

TEST_CASE("input.mouse_handler_press_cancels") {
    recorder<aqr::mouse_event> seen;
    seen.result = true;
    aqr::signal shown = true;
    const auto area = aqr::label("Area").on_mouse(seen.handler());
    input_fixture app{aqr::column({aqr::when(shown, [=] { return area; })})};
    app.send(aqr::mouse_event_type::press, center(area), aqr::mouse_button::left);
    shown.set(false);
    aqr::flush_updates();
    CHECK(seen.count(aqr::mouse_event_type::cancel) == 1);
}

TEST_CASE("input.mouse_handler_disabled_and_scroll") {
    recorder<aqr::mouse_event> seen;
    seen.result = true;
    aqr::signal off = true;
    const auto area = aqr::label("Area").on_mouse(seen.handler()).disabled(off);
    input_fixture app{aqr::column({area})};
    app.send(aqr::mouse_event_type::press, center(area), aqr::mouse_button::left);
    app.send(aqr::mouse_event_type::release, center(area), aqr::mouse_button::left);
    CHECK(seen.events.empty());
    off.set(false);
    aqr::flush_updates();
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::scroll, .position = center(area), .button = aqr::mouse_button::none, .scroll = {0, 30}});
    CHECK(seen.count(aqr::mouse_event_type::scroll) == 1);
}

TEST_CASE("input.scroll_handler_keeps_scroll_view_still") {
    recorder<aqr::mouse_event> seen;
    seen.result = true;
    const auto tall = aqr::label("Tall").height(1000).on_mouse(seen.handler());
    const auto view = aqr::scroll_view(tall).height(100);
    input_fixture app{aqr::column({view})};
    const auto before = input_bounds_of(tall).y;
    app.mouse.dispatch(app.shown.root(), {.type = aqr::mouse_event_type::scroll, .position = center(view), .button = aqr::mouse_button::none, .scroll = {0, 50}});
    aqr::flush_updates();
    app.paint();
    CHECK(seen.count(aqr::mouse_event_type::scroll) == 1);
    CHECK(input_bounds_of(tall).y == before);
}

TEST_CASE("input.key_handlers") {
    int clicks = 0;
    std::vector<aqr::key> outer;
    const auto button = aqr::button("Go").on_click([&] { ++clicks; }).on_key([&](const aqr::key_event& event) {
        return event.key == aqr::key::enter;
    });
    const auto area = aqr::column({button}).on_key([&](const aqr::key_event& event) {
        outer.push_back(event.key);
        return event.key == aqr::key::f5;
    });
    input_fixture app{aqr::column({area, aqr::button("Other")})};
    app.key(aqr::key::tab);
    CHECK(node_of(button)->has_focus());
    CHECK(app.key(aqr::key::enter));
    CHECK(clicks == 0);
    app.key(aqr::key::space);
    CHECK(clicks == 1);
    CHECK(app.key(aqr::key::f5));
    CHECK(outer.back() == aqr::key::f5);
    app.key(aqr::key::tab);
    CHECK(outer.back() == aqr::key::tab);
    CHECK(!node_of(button)->has_focus());
    const auto seen = outer.size();
    app.key(aqr::key::f5);
    CHECK(outer.size() == seen);
}

TEST_CASE("input.widget_shortcuts") {
    int saved = 0;
    int found = 0;
    aqr::signal off = false;
    aqr::signal hidden = false;
    const auto field = aqr::text_input(aqr::signal(std::string()));
    const auto tools = aqr::label("Tools")
                           .on_shortcut({.key = aqr::key::s, .modifiers = {.control = true}}, [&] { ++saved; })
                           .on_shortcut({.key = aqr::key::f, .modifiers = {.control = true}}, [&] { ++found; }, aqr::shortcut_scope::application)
                           .disabled(off);
    input_fixture app{aqr::column({field, aqr::column({tools}).visible([=] { return !hidden(); })})};
    app.key(aqr::key::tab);
    CHECK(node_of(field)->has_focus());
    CHECK(app.key(aqr::key::s, {.control = true}));
    CHECK(saved == 1);
    app.key(aqr::key::s, {.shift = true, .control = true});
    CHECK(saved == 1);
    CHECK(app.key(aqr::key::f, {.control = true}));
    CHECK(found == 1);
    off.set(true);
    aqr::flush_updates();
    CHECK(!app.key(aqr::key::s, {.control = true}));
    off.set(false);
    hidden.set(true);
    aqr::flush_updates();
    CHECK(!app.key(aqr::key::s, {.control = true}));
    hidden.set(false);
    aqr::flush_updates();

    const aqr::key_event save{.type = aqr::key_event_type::press, .key = aqr::key::s, .modifiers = {.control = true}, .text = {}};
    const aqr::key_event find{.type = aqr::key_event_type::press, .key = aqr::key::f, .modifiers = {.control = true}, .text = {}};
    CHECK(!aqr::detail::find_application_shortcut(app.shown.root(), save));
    CHECK(aqr::detail::find_application_shortcut(app.shown.root(), find));
    CHECK(saved == 1);
    CHECK(found == 2);
    CHECK_ABORTS(std::ignore = aqr::label("x").on_shortcut({}, [] {}));
}

TEST_CASE("input.shortcut_text_names_new_keys") {
    CHECK(aqr::shortcut_text({.key = aqr::key::f13, .modifiers = {}}) == "F13");
    CHECK(aqr::shortcut_text({.key = aqr::key::print_screen, .modifiers = {.control = true}}) == "Ctrl+Print Screen");
    CHECK(aqr::shortcut_text({.key = aqr::key::shift, .modifiers = {}}) == "Shift");
}

TEST_CASE("input.tap_acts_as_mouse") {
    int clicks = 0;
    const auto button = aqr::button("Tap").on_click([&] { ++clicks; });
    input_fixture app{aqr::column({button})};
    CHECK(app.touched(aqr::touch_event_type::down, center(button)));
    CHECK(node_of(button)->current_state().pressed);
    CHECK(app.touched(aqr::touch_event_type::up, center(button)));
    CHECK(clicks == 1);
    CHECK(!node_of(button)->current_state().hovered);

    app.touched(aqr::touch_event_type::down, center(button), 1);
    CHECK(!app.touched(aqr::touch_event_type::down, center(button), 2));
    app.touched(aqr::touch_event_type::up, center(button), 2);
    CHECK(clicks == 1);
    app.touched(aqr::touch_event_type::cancel, center(button), 1);
    CHECK(clicks == 1);
    CHECK(!node_of(button)->current_state().pressed);
}

TEST_CASE("input.touch_handler_takes_contact") {
    recorder<aqr::touch_event> seen;
    seen.result = true;
    recorder<aqr::mouse_event> mouse;
    const auto pad = aqr::label("Pad").height(100).on_touch(seen.handler()).on_mouse(mouse.handler());
    input_fixture app{aqr::column({aqr::label("Above").height(20), pad})};
    const auto box = input_bounds_of(pad);
    app.touched(aqr::touch_event_type::down, {50, 70});
    CHECK(seen.count(aqr::touch_event_type::down) == 1);
    CHECK(seen.events.back().position.x == 50 - box.x);
    CHECK(seen.events.back().position.y == 70 - box.y);
    seen.result = false;
    app.touched(aqr::touch_event_type::move, {300, 10});
    app.touched(aqr::touch_event_type::up, {300, 10});
    CHECK(seen.count(aqr::touch_event_type::move) == 1);
    CHECK(seen.count(aqr::touch_event_type::up) == 1);
    CHECK(mouse.events.empty());
}

TEST_CASE("input.pan_cancels_mouse_press") {
    int clicks = 0;
    recorder<aqr::pan_event> pans;
    pans.result = true;
    const auto button = aqr::button("Row").on_click([&] { ++clicks; });
    const auto list = aqr::column({button}).on_pan(pans.handler(), aqr::pan_axis::vertical);
    input_fixture app{aqr::column({list})};
    const auto start = center(button);
    app.touched(aqr::touch_event_type::down, start);
    CHECK(node_of(button)->current_state().pressed);
    app.touched(aqr::touch_event_type::move, {start.x + 10, start.y});
    CHECK(pans.events.empty());
    app.touched(aqr::touch_event_type::move, {start.x + 10, start.y + 20});
    CHECK(pans.count(aqr::gesture_phase::begin) == 1);
    CHECK(pans.events.back().translation.y == 20);
    CHECK(pans.events.back().translation.x == 10);
    CHECK(!node_of(button)->current_state().pressed);
    app.touched(aqr::touch_event_type::move, {start.x + 10, start.y + 25});
    CHECK(pans.count(aqr::gesture_phase::update) == 1);
    CHECK(pans.events.back().delta.y == 5);
    app.touched(aqr::touch_event_type::up, {start.x + 10, start.y + 25});
    CHECK(pans.count(aqr::gesture_phase::end) == 1);
    CHECK(clicks == 0);

    app.touched(aqr::touch_event_type::down, start);
    app.touched(aqr::touch_event_type::move, {start.x + 3, start.y});
    app.touched(aqr::touch_event_type::up, {start.x + 3, start.y});
    CHECK(clicks == 1);
}

TEST_CASE("input.pan_arena_picks_direction") {
    recorder<aqr::pan_event> outer;
    recorder<aqr::pan_event> inner;
    outer.result = true;
    inner.result = true;
    const auto cell = aqr::label("Cell").height(50);
    const auto strip = aqr::row({cell}).on_pan(inner.handler(), aqr::pan_axis::horizontal);
    const auto page = aqr::column({strip}).on_pan(outer.handler(), aqr::pan_axis::vertical);
    input_fixture app{aqr::column({page})};
    const auto start = center(cell);
    app.touched(aqr::touch_event_type::down, start);
    app.touched(aqr::touch_event_type::move, {start.x, start.y + 30});
    app.touched(aqr::touch_event_type::up, {start.x, start.y + 30});
    CHECK(outer.count(aqr::gesture_phase::begin) == 1);
    CHECK(inner.events.empty());
    app.touched(aqr::touch_event_type::down, start);
    app.touched(aqr::touch_event_type::move, {start.x + 30, start.y});
    app.touched(aqr::touch_event_type::cancel, {start.x + 30, start.y});
    CHECK(inner.count(aqr::gesture_phase::begin) == 1);
    CHECK(inner.count(aqr::gesture_phase::cancel) == 1);
    CHECK(outer.count(aqr::gesture_phase::begin) == 1);

    inner.result = false;
    const auto any = aqr::column({aqr::row({cell}).on_pan(inner.handler())}).on_pan(outer.handler());
    input_fixture second{aqr::column({any})};
    const auto point = center(cell);
    second.touched(aqr::touch_event_type::down, point);
    second.touched(aqr::touch_event_type::move, {point.x + 30, point.y});
    CHECK(inner.count(aqr::gesture_phase::begin) == 2);
    CHECK(outer.count(aqr::gesture_phase::begin) == 2);
    second.touched(aqr::touch_event_type::up, {point.x + 30, point.y});
    CHECK(outer.count(aqr::gesture_phase::end) == 2);
}

TEST_CASE("input.touchpad_pan") {
    recorder<aqr::pan_event> pans;
    pans.result = true;
    const auto area = aqr::label("Area").height(100).on_pan(pans.handler(), aqr::pan_axis::horizontal);
    input_fixture app{aqr::column({area})};
    const auto at = center(area);
    CHECK(!app.swiped(aqr::gesture_phase::begin, at));
    CHECK(!app.swiped(aqr::gesture_phase::update, at, {1, 0}));
    CHECK(!app.swiped(aqr::gesture_phase::update, at, {1, 20}));
    CHECK(app.swiped(aqr::gesture_phase::update, at, {30, 20}));
    CHECK(pans.count(aqr::gesture_phase::begin) == 1);
    CHECK(pans.events.back().fingers == 3);
    CHECK(app.swiped(aqr::gesture_phase::update, at, {40, 20}));
    CHECK(app.swiped(aqr::gesture_phase::end, at, {40, 20}));
    CHECK(pans.count(aqr::gesture_phase::update) == 1);
    CHECK(pans.count(aqr::gesture_phase::end) == 1);
    CHECK(!app.swiped(aqr::gesture_phase::update, at, {40, 20}));
}

TEST_CASE("input.touchpad_pinch") {
    std::vector<aqr::pinch_event> outer;
    int declined = 0;
    const auto inner = aqr::label("Inner").height(50).on_pinch([&](const aqr::pinch_event&) {
        ++declined;
        return false;
    });
    const auto area = aqr::column({aqr::label("Top").height(30), inner}).on_pinch([&](const aqr::pinch_event& event) {
        outer.push_back(event);
        return true;
    });
    input_fixture app{aqr::column({aqr::label("Above").height(20), area})};
    const auto at = center(inner);
    const auto send = [&](aqr::gesture_phase phase, float scale, float rotation) {
        const bool used = app.touch.dispatch(app.shown.root(), aqr::pinch_event{.phase = phase, .position = at, .delta = {1, 2}, .scale = scale, .rotation = rotation, .fingers = 2});
        aqr::flush_updates();
        return used;
    };
    CHECK(send(aqr::gesture_phase::begin, 1, 0));
    CHECK(declined == 1);
    CHECK(outer.size() == 1);
    CHECK(outer.back().position.y == at.y - input_bounds_of(area).y);
    CHECK(send(aqr::gesture_phase::update, 1.5f, 10));
    CHECK(outer.back().scale == 1.5f);
    CHECK(outer.back().rotation == 10);
    CHECK(send(aqr::gesture_phase::end, 1.5f, 0));
    CHECK(outer.back().phase == aqr::gesture_phase::end);
    CHECK(declined == 1);
    CHECK(!send(aqr::gesture_phase::update, 2, 0));
    CHECK(outer.size() == 3);
}

struct drop_log {
    std::vector<aqr::file_drop_event> events;
    std::vector<std::vector<std::filesystem::path>> paths;

    auto handler(bool takes) {
        return [this, takes](const aqr::file_drop_event& event) {
            events.push_back(event);
            paths.emplace_back(event.paths.begin(), event.paths.end());
            return takes;
        };
    }

    std::size_t count(aqr::drop_phase phase) const {
        return static_cast<std::size_t>(std::ranges::count(events, phase, &aqr::file_drop_event::phase));
    }
};

TEST_CASE("input.file_drops_bubble") {
    drop_log outer;
    drop_log inner;
    aqr::signal takes = false;
    const auto target = aqr::label("Inner").height(50).on_file_drop([&](const aqr::file_drop_event& event) {
        inner.handler(false)(event);
        return takes();
    });
    const auto area = aqr::column({aqr::label("Top").height(30), target}).on_file_drop(outer.handler(true));
    input_fixture app{aqr::column({aqr::label("Above").height(20), area})};
    aqr::detail::drop_dispatcher drops;
    const std::vector<std::filesystem::path> files = {"/games/a.wua"};
    const auto send = [&](aqr::drop_phase phase, aqr::point at) {
        return drops.dispatch(app.shown.root(), {.phase = phase, .position = at, .files = true, .paths = files}).has_value();
    };
    const auto at = center(target);

    CHECK(send(aqr::drop_phase::enter, at));
    CHECK(inner.count(aqr::drop_phase::enter) == 1);
    CHECK(outer.count(aqr::drop_phase::enter) == 1);
    CHECK(outer.events.back().position.y == at.y - input_bounds_of(area).y);
    CHECK(outer.paths.back() == files);
    CHECK(send(aqr::drop_phase::move, at));
    CHECK(inner.count(aqr::drop_phase::move) == 1);
    CHECK(outer.count(aqr::drop_phase::move) == 1);

    takes.set(true);
    CHECK(send(aqr::drop_phase::move, at));
    CHECK(inner.count(aqr::drop_phase::move) == 2);
    CHECK(outer.count(aqr::drop_phase::move) == 1);
    CHECK(outer.count(aqr::drop_phase::leave) == 1);

    CHECK(send(aqr::drop_phase::move, {at.x, input_bounds_of(area).y + 5}));
    CHECK(inner.count(aqr::drop_phase::leave) == 1);
    CHECK(outer.count(aqr::drop_phase::enter) == 2);

    CHECK(send(aqr::drop_phase::move, at));
    CHECK(send(aqr::drop_phase::drop, at));
    CHECK(inner.count(aqr::drop_phase::drop) == 1);
    CHECK(outer.count(aqr::drop_phase::drop) == 0);
    CHECK(inner.paths.back() == files);
    CHECK(!send(aqr::drop_phase::drop, at));
}

TEST_CASE("input.file_drop_leaves_and_refusals") {
    drop_log zone;
    aqr::signal disabled = false;
    const auto target = aqr::label("Zone").height(40).on_file_drop(zone.handler(true)).disabled(disabled);
    input_fixture app{aqr::column({aqr::label("Above").height(20), target})};
    aqr::detail::drop_dispatcher drops;
    const auto at = center(target);
    const auto send = [&](aqr::drop_phase phase, aqr::point position) {
        return drops.dispatch(app.shown.root(), {.phase = phase, .position = position, .files = true}).has_value();
    };

    CHECK(!send(aqr::drop_phase::enter, {at.x, 5}));
    CHECK(zone.events.empty());
    CHECK(send(aqr::drop_phase::move, at));
    CHECK(zone.count(aqr::drop_phase::enter) == 1);
    CHECK(!send(aqr::drop_phase::leave, at));
    CHECK(zone.count(aqr::drop_phase::leave) == 1);
    CHECK(!send(aqr::drop_phase::drop, at));
    CHECK(zone.count(aqr::drop_phase::drop) == 0);

    disabled.set(true);
    aqr::flush_updates();
    CHECK(!send(aqr::drop_phase::enter, at));
    CHECK(zone.count(aqr::drop_phase::enter) == 1);
}

TEST_CASE("input.drops_of_any_format") {
    std::vector<aqr::drop_event> seen;
    std::vector<std::vector<std::string>> types;
    drop_log files;
    const auto zone = aqr::label("Zone").height(40).on_drop([&](const aqr::drop_event& event) -> std::optional<aqr::drop_answer> {
        seen.push_back(event);
        types.emplace_back(event.mime_types.begin(), event.mime_types.end());

        if (!std::ranges::contains(event.mime_types, "text/plain")) {
            return std::nullopt;
        }

        return aqr::drop_answer{.actions = aqr::drop_action::copy | aqr::drop_action::move, .preferred = aqr::drop_action::move};
    });
    const auto area = aqr::column({zone}).on_file_drop(files.handler(true));
    input_fixture app{aqr::column({aqr::label("Above").height(20), area})};
    aqr::detail::drop_dispatcher drops;
    const auto at = center(zone);
    const std::vector<std::string> text = {"text/plain"};
    const std::vector<std::string> image = {"image/png"};

    const auto answer = drops.dispatch(app.shown.root(), {.phase = aqr::drop_phase::enter, .position = at, .mime_types = text});
    REQUIRE(answer.has_value());
    CHECK(answer->actions == (aqr::drop_action::copy | aqr::drop_action::move));
    CHECK(answer->preferred == aqr::drop_action::move);
    CHECK(seen.back().position.y == at.y - input_bounds_of(zone).y);
    CHECK(types.back() == text);
    CHECK(files.events.empty());

    std::string requested;
    const auto taken = drops.dispatch(
        app.shown.root(),
        {.phase = aqr::drop_phase::drop, .position = at, .mime_types = text, .action = aqr::drop_action::move, .request = [&](std::string_view type, auto) { requested = type; }}
    );
    CHECK(taken.has_value());
    CHECK(seen.back().phase == aqr::drop_phase::drop);
    CHECK(seen.back().action == aqr::drop_action::move);
    seen.back().request("text/plain", {});
    CHECK(requested == "text/plain");

    CHECK(!drops.dispatch(app.shown.root(), {.phase = aqr::drop_phase::enter, .position = at, .mime_types = image}));
    CHECK(files.events.empty());
    CHECK(drops.dispatch(app.shown.root(), {.phase = aqr::drop_phase::move, .position = at, .mime_types = image, .files = true}));
    CHECK(files.count(aqr::drop_phase::enter) == 1);
    CHECK(seen.back().phase == aqr::drop_phase::move);
    CHECK(drops.dispatch(app.shown.root(), {.phase = aqr::drop_phase::drop, .position = at, .mime_types = image, .files = true}));
    CHECK(files.count(aqr::drop_phase::drop) == 1);
    CHECK(seen.back().phase == aqr::drop_phase::leave);
}

TEST_CASE("input.drag_start") {
    std::vector<aqr::native_drag> started;
    bool allowed = true;
    const auto services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .start_drag = [&](aqr::native_drag drag) {
            started.push_back(std::move(drag));
            return allowed;
        },
    });
    const aqr::detail::input_window_scope scope(services);
    std::vector<aqr::point> presses;
    int clicks = 0;
    bool offers = true;
    std::optional<aqr::drag_result> finished;
    const auto source = aqr::label("Source").height(40).on_click([&](const aqr::mouse_event&) { ++clicks; }).on_drag_start([&](aqr::point at) -> std::optional<aqr::drag_request> {
        presses.push_back(at);

        if (!offers) {
            return std::nullopt;
        }

        return aqr::drag_request{
            .formats = {aqr::text_clipboard_format("dragged")},
            .actions = aqr::drop_action::copy | aqr::drop_action::move,
            .icon = aqr::image::from_premultiplied_rgba(2, 1, std::vector<std::uint8_t>(8, 255)).with_scale(2),
            .hotspot = {1, 0.5f},
            .on_finished = [&](aqr::drag_result result) { finished = result; },
        };
    });
    input_fixture app{aqr::column({aqr::label("Above").height(20), source})};
    const auto at = center(source);

    app.send(aqr::mouse_event_type::press, at, aqr::mouse_button::left);
    app.send(aqr::mouse_event_type::move, {at.x + 2, at.y});
    CHECK(presses.empty());
    app.send(aqr::mouse_event_type::move, {at.x + 10, at.y});
    REQUIRE(presses.size() == 1);
    CHECK(presses[0].x == at.x - input_bounds_of(source).x);
    CHECK(presses[0].y == at.y - input_bounds_of(source).y);
    REQUIRE(started.size() == 1);
    REQUIRE(started[0].formats.size() == 1);
    CHECK(started[0].formats[0].mime_type == aqr::text_mime_type);
    CHECK(started[0].actions == (aqr::drop_action::copy | aqr::drop_action::move));
    CHECK(started[0].icon_width == 2);
    CHECK(started[0].icon_height == 1);
    CHECK(started[0].icon_pixels.size() == 8);
    CHECK(started[0].icon_scale == 2);
    CHECK(started[0].hotspot.x == 1);
    started[0].on_finished({.action = aqr::drop_action::move, .dropped = true});
    REQUIRE(finished.has_value());
    CHECK(finished->action == aqr::drop_action::move);
    CHECK(finished->dropped);

    app.send(aqr::mouse_event_type::release, {at.x + 10, at.y}, aqr::mouse_button::left);
    CHECK(clicks == 0);

    offers = false;
    app.send(aqr::mouse_event_type::press, at, aqr::mouse_button::left);
    app.send(aqr::mouse_event_type::move, {at.x + 10, at.y});
    CHECK(presses.size() == 2);
    CHECK(started.size() == 1);
    app.send(aqr::mouse_event_type::release, at, aqr::mouse_button::left);
    CHECK(clicks == 1);

    offers = true;
    allowed = false;
    app.send(aqr::mouse_event_type::press, at, aqr::mouse_button::left);
    app.send(aqr::mouse_event_type::move, {at.x + 10, at.y});
    CHECK(started.size() == 2);
    app.send(aqr::mouse_event_type::release, at, aqr::mouse_button::left);
    CHECK(clicks == 2);

    allowed = true;
    app.send(aqr::mouse_event_type::press, at, aqr::mouse_button::right);
    app.send(aqr::mouse_event_type::move, {at.x + 10, at.y});
    CHECK(started.size() == 2);
}

TEST_CASE("input.pan_claims") {
    CHECK(aqr::detail::pan_claims(aqr::pan_axis::any, {3, 3}, 4));
    CHECK(!aqr::detail::pan_claims(aqr::pan_axis::any, {2, 2}, 4));
    CHECK(aqr::detail::pan_claims(aqr::pan_axis::horizontal, {5, 5}, 4));
    CHECK(!aqr::detail::pan_claims(aqr::pan_axis::vertical, {5, 5}, 4));
    CHECK(aqr::detail::pan_claims(aqr::pan_axis::vertical, {-1, -6}, 4));
}

TEST_CASE("input.window_input_options") {
    aqr::signal hide = false;
    const auto shown = aqr::window(aqr::label("Game")).on_key([](const aqr::key_event&) { return true; }).on_mouse([](const aqr::mouse_event&) { return false; }).hide_cursor(hide);
    CHECK(static_cast<bool>(shown.on_key()));
    CHECK(static_cast<bool>(shown.on_mouse()));
    CHECK(!shown.cursor_hidden());
    hide.set(true);
    aqr::flush_updates();
    CHECK(shown.cursor_hidden());
}

TEST_CASE("input.cursors") {
    aqr::signal grabbing = false;
    const auto plain = aqr::label("Plain");
    const auto field = aqr::text_input("").width(100);
    const auto handle = aqr::label("Handle")
                            .cursor([grabbing] { return grabbing() ? aqr::cursor_shape::grabbing : aqr::cursor_shape::grab; })
                            .on_mouse([](const aqr::mouse_event& event) { return event.type == aqr::mouse_event_type::press; });
    const auto outside = aqr::label("Outside");
    input_fixture app{aqr::column({aqr::column({plain, field}).cursor(aqr::cursor_shape::move), handle, outside})};

    app.send(aqr::mouse_event_type::move, center(plain));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::move);
    app.send(aqr::mouse_event_type::move, center(field));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::text);
    app.send(aqr::mouse_event_type::move, center(handle));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::grab);

    grabbing.set(true);
    aqr::flush_updates();
    CHECK(app.mouse.cursor() == aqr::cursor_shape::grabbing);

    app.send(aqr::mouse_event_type::press, center(handle), aqr::mouse_button::left);
    app.send(aqr::mouse_event_type::move, center(outside));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::grabbing);
    app.send(aqr::mouse_event_type::release, center(outside), aqr::mouse_button::left);
    CHECK(app.mouse.cursor() == aqr::cursor_shape::arrow);
}
