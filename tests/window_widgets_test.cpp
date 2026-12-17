#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
import aqr.platform;
import aqr.image;
import aqr.gfx;

#include "widgets_helpers.hpp"

TEST_CASE("widgets.window_title_bar") {
    const auto bar = aqr::draw(aqr::size{50, 20}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {});
    const auto content = aqr::draw(aqr::size{100, 40}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {});
    const auto shown = aqr::window(content).title_bar(bar).padding(aqr::insets::uniform(10));
    CHECK(shown.title_bar().has_value());
    CHECK(aqr::window(aqr::label("Plain")).style().padding.top == 16);
    CHECK(shown.root().describe() == "window[draw(50x20), draw(100x40)]");

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, aqr::size{300, 200}, frame);
    const auto bar_bounds = aqr::detail::element_access::node_of(bar)->bounds();
    const auto content_bounds = aqr::detail::element_access::node_of(content)->bounds();
    CHECK(bar_bounds.x == 0);
    CHECK(bar_bounds.y == 0);
    CHECK(bar_bounds.width == 300);
    CHECK(bar_bounds.height == 20);
    CHECK(content_bounds.x == 10);
    CHECK(content_bounds.y == 30);
    CHECK(content_bounds.width == 280);
    const auto limits = aqr::detail::window_size_limits(shown, 1);
    CHECK(limits.min.height == 20 + 40 + 20);
    CHECK(aqr::detail::opening_size(shown, true, 1).height == 80);

    const auto with_menu = aqr::window(aqr::label("Text")).title_bar(aqr::label("Title")).menu_bar(aqr::menu_bar(aqr::menu_bar_item("File")));
    CHECK(with_menu.root().describe().starts_with(R"(window[label("Title"), menu_bar[)"));
}

TEST_CASE("widgets.window_edges") {
    using aqr::window_edge;
    using aqr::detail::edge_at;
    const aqr::size size{100, 80};
    CHECK(!edge_at({50, 40}, size, 6));
    CHECK(edge_at({50, 2}, size, 6) == window_edge::top);
    CHECK(edge_at({50, 79}, size, 6) == window_edge::bottom);
    CHECK(edge_at({0, 40}, size, 6) == window_edge::left);
    CHECK(edge_at({95, 40}, size, 6) == window_edge::right);
    CHECK(edge_at({1, 1}, size, 6) == window_edge::top_left);
    CHECK(edge_at({99, 1}, size, 6) == window_edge::top_right);
    CHECK(edge_at({1, 79}, size, 6) == window_edge::bottom_left);
    CHECK(edge_at({99, 79}, size, 6) == window_edge::bottom_right);
    CHECK(!edge_at({0, 0}, size, 0));
    CHECK(aqr::detail::resize_cursor(window_edge::top_left) == aqr::cursor_shape::resize_top_left);
}

TEST_CASE("widgets.dismissing_click") {
    using aqr::mouse_button;
    using aqr::mouse_event_type;
    aqr::detail::dismissing_click filter;
    const auto closes = [] { return true; };
    const auto stays = [] { return false; };
    const aqr::mouse_event press{.type = mouse_event_type::press, .button = mouse_button::left};
    const aqr::mouse_event move{.type = mouse_event_type::move};
    const aqr::mouse_event release{.type = mouse_event_type::release, .button = mouse_button::left};
    CHECK(filter.drops(press, closes));
    CHECK(!filter.drops(move, closes));
    CHECK(filter.drops(release, closes));
    CHECK(!filter.drops(press, stays));
    CHECK(!filter.drops(release, stays));
    int asked = 0;
    CHECK(!filter.drops(move, [&] { return ++asked, true; }));
    CHECK(asked == 0);
    CHECK(filter.drops(press, closes));
    CHECK(!filter.drops({.type = mouse_event_type::cancel}, closes));
    CHECK(!filter.drops(release, stays));
    CHECK(filter.drops({.type = mouse_event_type::press, .button = mouse_button::right}, closes));
    CHECK(!filter.drops(release, stays));
    CHECK(filter.drops({.type = mouse_event_type::release, .button = mouse_button::right}, stays));
}

TEST_CASE("widgets.submenu_passes_outside_clicks") {
    const auto item = aqr::submenu("More", aqr::menu_item("Inner"));
    const auto& source = aqr::detail::element_access::node_of(item)->popup();
    CHECK((source && source->click == aqr::outside_click::passes));
    const aqr::signal<bool> open = false;
    const auto field = aqr::button("Open").popup(open, aqr::label("Content"));
    CHECK(aqr::detail::element_access::node_of(field)->popup()->click == aqr::outside_click::closes);
}

struct fake_child_surface final : aqr::detail::child_surface_backend {
    struct record {
        std::vector<aqr::rect> placed;
        bool shown = false;
        bool destroyed = false;
        int presented = 0;
    };

    std::shared_ptr<record> log;

    explicit fake_child_surface(std::shared_ptr<record> log) : log(std::move(log)) {}
    fake_child_surface(const fake_child_surface&) = delete;
    fake_child_surface& operator=(const fake_child_surface&) = delete;
    ~fake_child_surface() override { log->destroyed = true; }

    aqr::native_handles handles() const override { return aqr::wayland_handles{}; }
    float scale() const override { return 2; }
    void place(aqr::rect bounds) override {
        log->placed.push_back(bounds);
        log->shown = true;
    }
    void hide() override { log->shown = false; }
    void parent_presented() override { ++log->presented; }
};

TEST_CASE("widgets.native_view_layout_size") {
    const auto view = aqr::native_view();
    CHECK(view.describe() == "native_view");
    const auto initial_width = view.measure_width(1);
    const auto initial_height = view.measure_height(0, 1);
    CHECK(initial_width.min == 0);
    CHECK(initial_width.preferred == 0);
    CHECK(initial_width.max == std::numeric_limits<float>::infinity());
    CHECK(initial_height.min == 0);
    CHECK(initial_height.preferred == 0);
    CHECK(initial_height.max == std::numeric_limits<float>::infinity());

    const aqr::signal preferred_width = 100.0f;
    const aqr::signal preferred_height = 50.0f;
    view.preferred_width(preferred_width).preferred_height([preferred_height] { return preferred_height(); });
    const auto root = aqr::column(aqr::layout_item(view).stretch(1));
    const auto arrange = [&](aqr::size size) {
        root.measure(1);
        root.arrange({0, 0, size.width, size.height});
        const auto bounds = view.bounds_in(root);
        REQUIRE(bounds.has_value());
        return *bounds;
    };

    CHECK(view.measure_width(1).preferred == 100);
    CHECK(view.measure_height(100, 1).preferred == 50);
    const auto small = arrange({60, 30});
    CHECK(small.width == 60);
    CHECK(small.height == 30);

    view.min_width(80).min_height(40);
    const auto minimum = arrange({60, 30});
    CHECK(minimum.width == 80);
    CHECK(minimum.height == 40);
    CHECK(view.measure_width(1).preferred == 100);
    CHECK(view.measure_height(100, 1).preferred == 50);

    preferred_width.set(120);
    preferred_height.set(70);
    aqr::flush_updates();
    CHECK(view.measure_width(1).min == 80);
    CHECK(view.measure_width(1).preferred == 120);
    CHECK(view.measure_height(120, 1).min == 40);
    CHECK(view.measure_height(120, 1).preferred == 70);

    const auto large = arrange({200, 100});
    CHECK(large.width == 200);
    CHECK(large.height == 100);

    view.width(25).height(15);
    const auto fixed = arrange({200, 100});
    CHECK(fixed.width == 25);
    CHECK(fixed.height == 15);
}

TEST_CASE("widgets.native_view_surface_uses_layout_size") {
    const auto record = std::make_shared<fake_child_surface::record>();
    int created = 0;
    std::vector<aqr::native_view_size> attached;
    std::vector<aqr::native_view_size> resized;
    const auto view = aqr::native_view()
                          .preferred_width(320)
                          .preferred_height(200)
                          .on_attach([&](const aqr::native_handles&, aqr::native_view_size pixels) { attached.push_back(pixels); })
                          .on_resize([&](aqr::native_view_size pixels) { resized.push_back(pixels); });
    const auto shown = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    const auto paint = [&](aqr::size size) {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, size, frame);
    };
    paint({0, 0});
    const auto updates = aqr::detail::element_access::updates(shown.root());
    updates->services = std::make_shared<aqr::detail::window_services>();
    updates->services->create_child_surface = [&]() -> std::expected<aqr::native_child_surface, std::string> {
        ++created;
        return aqr::detail::make_child_surface(std::make_unique<fake_child_surface>(record));
    };
    paint({0, 40});
    paint({80, 0});
    CHECK(created == 0);
    CHECK(attached.empty());

    paint({80, 40});
    CHECK(created == 1);
    CHECK(attached == std::vector{aqr::native_view_size{.width = 160, .height = 80, .scale = 2}});
    CHECK(record->shown);
    paint({120, 60});
    CHECK(resized == std::vector{aqr::native_view_size{.width = 240, .height = 120, .scale = 2}});

    paint({0, 60});
    CHECK_FALSE(record->shown);
    paint({120, 0});
    CHECK_FALSE(record->shown);
    CHECK(resized.size() == 1);
    paint({120, 60});
    CHECK(record->shown);
    CHECK(created == 1);
    CHECK(attached.size() == 1);
    CHECK(resized.size() == 1);
}

TEST_CASE("widgets.native_view") {
    const auto record = std::make_shared<fake_child_surface::record>();
    int created = 0;
    std::vector<aqr::native_view_size> attached;
    std::vector<aqr::native_view_size> resized;
    int detached = 0;
    std::vector<aqr::point> pressed;
    std::vector<aqr::key> keys;
    std::vector<bool> focus;
    std::vector<bool> visible;
    std::vector<std::string> committed;
    const aqr::signal<aqr::size> size(aqr::size{100, 50});
    const aqr::signal<std::optional<aqr::text_input_state>> input_method(std::nullopt);
    const aqr::signal<aqr::cursor_shape> shape(aqr::cursor_shape::arrow);
    const auto view = aqr::native_view()
                          .preferred_size(size)
                          .on_attach([&](const aqr::native_handles&, aqr::native_view_size pixels) { attached.push_back(pixels); })
                          .on_resize([&](aqr::native_view_size pixels) { resized.push_back(pixels); })
                          .on_detach([&] { ++detached; })
                          .on_mouse([&](const aqr::mouse_event& event) {
                              if (event.type == aqr::mouse_event_type::press) {
                                  pressed.push_back(event.position);
                              }

                              return true;
                          })
                          .on_key([&](const aqr::key_event& event) {
                              keys.push_back(event.key);
                              return event.key != aqr::key::tab;
                          })
                          .on_focus([&](bool focused) { focus.push_back(focused); })
                          .on_visible([&](bool shown) { visible.push_back(shown); })
                          .input_method(input_method)
                          .on_text_input([&](const aqr::text_input_event& event) {
                              committed.push_back(event.commit);
                              return true;
                          })
                          .cursor(shape);
    const auto spacer = aqr::draw(aqr::size{10, 20}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {});
    const auto content = aqr::column({spacer, view, aqr::button("Next")}).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start);
    const auto shown = aqr::window(content).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    const auto paint = [&] {
        aqr::canvas frame(atlas, 2);
        aqr::paint_window(shown, {400, 300}, frame);
    };

    paint();
    CHECK(shown.root().describe().contains("native_view"));
    CHECK(attached.empty());

    const auto updates = aqr::detail::element_access::updates(shown.root());
    updates->services = std::make_shared<aqr::detail::window_services>();
    updates->services->create_child_surface = [&]() -> std::expected<aqr::native_child_surface, std::string> {
        ++created;
        return aqr::detail::make_child_surface(std::make_unique<fake_child_surface>(record));
    };
    paint();
    const auto bounds = aqr::detail::element_access::node_of(view)->bounds();
    CHECK(created == 1);
    CHECK(attached.size() == 1);
    CHECK(attached[0] == aqr::native_view_size{.width = 200, .height = 100, .scale = 2});
    CHECK(record->shown);
    CHECK(record->placed.back().x == bounds.x);
    CHECK(record->placed.back().y == bounds.y);
    CHECK(bounds.y >= 20);
    CHECK(bounds.width == 100);
    CHECK(visible == std::vector{true});
    aqr::detail::presented_child_surfaces(*updates);
    CHECK(record->presented == 1);

    size.set(aqr::size{60, 40});
    aqr::flush_updates();
    paint();
    CHECK(created == 1);
    CHECK(attached.size() == 1);
    CHECK(resized.size() == 1);
    CHECK(resized[0] == aqr::native_view_size{.width = 120, .height = 80, .scale = 2});

    aqr::detail::mouse_dispatcher input;
    click_at(input, shown.root(), {bounds.x + 5, bounds.y + 7});
    CHECK(pressed.size() == 1);
    CHECK(pressed[0].x == 5);
    CHECK(pressed[0].y == 7);
    CHECK(focus == std::vector{true});
    CHECK(aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::a, .modifiers = {}, .text = "a"}));
    CHECK(keys == std::vector{aqr::key::a});
    CHECK(!aqr::detail::input_method_state(shown.root()));
    input_method.set(aqr::text_input_state{.surrounding_text = "ab", .cursor = 1, .anchor = 1, .caret = {3, 4, 1, 10}});
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    const auto state = aqr::detail::input_method_state(shown.root());
    CHECK((state && state->cursor == 1 && state->caret.x == bounds.x + 3 && state->caret.y == bounds.y + 4));
    CHECK(aqr::detail::dispatch_text_input(shown.root(), {.delete_before = 0, .delete_after = 0, .commit = "\u00e9", .preedit = {}, .preedit_cursor = {}}));
    CHECK(committed == std::vector<std::string>{"\u00e9"});
    aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::tab, .modifiers = {}, .text = {}});
    CHECK(keys.size() == 2);
    CHECK(focus == std::vector{true, false});
    shape.set(aqr::cursor_shape::pointer);
    aqr::flush_updates();
    CHECK(aqr::detail::element_access::node_of(view)->cursor() == aqr::cursor_shape::pointer);

    {
        aqr::canvas frame(atlas, 2);
        aqr::detail::begin_child_surfaces(*updates);
        frame.push_clip({0, 0, 400, bounds.y + 10});
        shown.root().paint(frame);
        aqr::detail::end_child_surfaces(*updates);
    }
    CHECK(!record->shown);
    paint();
    CHECK(record->shown);
    aqr::detail::begin_child_surfaces(*updates);
    aqr::detail::end_child_surfaces(*updates);
    CHECK(!record->shown);
    paint();
    CHECK(record->shown);
    CHECK(created == 1);
    CHECK(attached.size() == 1);
    CHECK(visible == std::vector{true, false, true, false, true});

    {
        aqr::canvas frame(atlas, 2);
        aqr::detail::begin_child_surfaces(*updates);
        frame.push_rounded_clip(bounds, 12);
        shown.root().paint(frame);
        aqr::detail::end_child_surfaces(*updates);
        CHECK_FALSE(record->shown);
    }

    paint();
    CHECK(record->shown);
    aqr::detail::release_child_surfaces(*updates);
    CHECK(detached == 1);
    CHECK(record->destroyed);
    record->destroyed = false;
    paint();
    CHECK(created == 2);
    CHECK(attached.size() == 2);
    CHECK(attached[1] == aqr::native_view_size{.width = 120, .height = 80, .scale = 2});
    CHECK(visible == std::vector{true, false, true, false, true, false, true, true});

    aqr::detail::element_access::unmount(shown.root());
    CHECK(detached == 2);
    CHECK(record->destroyed);
}

TEST_CASE("widgets.native_view_error") {
    std::vector<std::string> errors;
    int attached = 0;
    const auto view = aqr::native_view()
                          .on_attach([&](const aqr::native_handles&, aqr::native_view_size) { ++attached; })
                          .on_error([&](const std::string& message) { errors.push_back(message); });
    const auto shown = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    const auto paint = [&] {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {100, 100}, frame);
    };
    paint();
    aqr::detail::element_access::updates(shown.root())->services = std::make_shared<aqr::detail::window_services>();
    aqr::detail::element_access::updates(shown.root())->services->create_child_surface = [] {
        return std::expected<aqr::native_child_surface, std::string>(std::unexpect, "no subsurfaces");
    };
    paint();
    paint();
    CHECK(errors == std::vector<std::string>{"no subsurfaces"});
    CHECK(attached == 0);
}

TEST_CASE("widgets.window_drag") {
    int moves = 0;
    int toggles = 0;
    std::vector<aqr::point> menus;
    const auto services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = {},
        .request_clipboard_text = {},
        .set_primary_selection_text = {},
        .request_primary_selection_text = {},
        .begin_move = [&] { ++moves; },
        .show_window_menu = [&](aqr::point position) { menus.push_back(position); },
        .minimize = {},
        .toggle_maximized = [&] { ++toggles; },
        .close = {},
    });
    int clicks = 0;
    const auto title = aqr::label("Title");
    const auto close = aqr::button("Close").on_click([&] { ++clicks; });
    const auto bar = aqr::window_drag(aqr::row({title, close}).spacing(20));
    const auto root = aqr::column({bar}).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start);
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    aqr::detail::element_access::updates(root)->services = services;
    const auto size = root.measure(1);
    root.arrange({0, 0, size.width, size.height});
    CHECK(root.describe().contains("window_drag[row(20)[label(\"Title\"), button(\"Close\")]]"));

    const auto node_of = [](const aqr::element& value) { return aqr::detail::element_access::node_of(value); };
    const auto center = [&](const aqr::element& value) {
        const auto bounds = node_of(value)->bounds();
        return aqr::point{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    };
    CHECK(root.hit_test(center(title)) == node_of(title));
    CHECK(root.hit_test(center(close)) == node_of(close));

    aqr::detail::mouse_dispatcher mouse;
    const auto press = [&](aqr::point position, aqr::mouse_button button = aqr::mouse_button::left) {
        mouse.dispatch(root, {.type = aqr::mouse_event_type::press, .position = position, .button = button});
        mouse.dispatch(root, {.type = aqr::mouse_event_type::release, .position = position, .button = button});
    };
    press(center(title));
    CHECK(moves == 1);
    CHECK(toggles == 0);
    press(center(title));
    CHECK(moves == 1);
    CHECK(toggles == 1);
    press(center(title));
    CHECK(moves == 2);
    CHECK(toggles == 1);
    press(center(title), aqr::mouse_button::right);
    CHECK(menus.size() == 1);
    CHECK(menus[0].x == center(title).x);
    press(center(close));
    CHECK(clicks == 1);
    CHECK(moves == 2);
}

TEST_CASE("widgets.title_bar") {
    int moves = 0;
    int minimized = 0;
    int toggled = 0;
    int closed = 0;
    const auto services = std::make_shared<aqr::detail::window_services>();
    services->begin_move = [&] { ++moves; };
    services->minimize = [&] { ++minimized; };
    services->toggle_maximized = [&] { ++toggled; };
    services->close = [&] { ++closed; };
    int menu_clicks = 0;
    const auto menu = aqr::button("Menu").on_click([&] { ++menu_clicks; });
    constexpr aqr::color hover_close = aqr::rgb(0xab0001);
    const auto bar = aqr::title_bar("App").start(menu).style(aqr::title_bar_style{.hover_close = hover_close});
    const auto root = aqr::column({bar});
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    const auto updates = aqr::detail::element_access::updates(root);
    updates->services = services;
    const auto layout = [&] {
        root.measure(1);
        root.arrange({0, 0, 400, 40});
    };
    layout();
    CHECK(bar.describe() == R"(title_bar("App")[button("Menu"), empty])");

    const auto& state = static_cast<const aqr::detail::title_bar_node&>(*aqr::detail::element_access::node_of(bar));
    const auto center = [](aqr::rect bounds) { return aqr::point{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2}; };
    CHECK(state.buttons.size() == 3);
    CHECK(state.buttons.back().kind == aqr::detail::title_bar_node::button_kind::close);
    CHECK(state.buttons.back().bounds.x + state.buttons.back().bounds.width <= 400);
    CHECK(std::abs(state.title_origin.x + state.shaped.width / 2 - 200) < 1);

    aqr::detail::mouse_dispatcher mouse;
    const auto click = [&](aqr::point position) {
        mouse.dispatch(root, {.type = aqr::mouse_event_type::move, .position = position});
        mouse.dispatch(root, {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::left});
        mouse.dispatch(root, {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::left});
    };
    click(center(state.buttons[0].bounds));
    click(center(state.buttons[1].bounds));
    CHECK(minimized == 1);
    CHECK(toggled == 1);
    CHECK(moves == 0);
    mouse.dispatch(root, {.type = aqr::mouse_event_type::move, .position = center(state.buttons[2].bounds)});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    root.paint(frame);
    CHECK(std::ranges::any_of(frame.instances(), [&](const auto& instance) { return instance.color[0] == hover_close.r && instance.color[1] == hover_close.g; }));
    click(center(state.buttons[2].bounds));
    CHECK(closed == 1);
    click(center(aqr::detail::element_access::node_of(menu)->bounds()));
    CHECK(menu_clicks == 1);
    CHECK(moves == 0);
    click({200, 20});
    CHECK(moves == 1);

    updates->offered_actions.set(aqr::window_actions{.maximize = false, .minimize = false, .fullscreen = true, .window_menu = true});
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    layout();
    CHECK(state.buttons.size() == 1);
    updates->offered_actions.set(aqr::window_actions{});
    updates->reported_state.set(aqr::window_state{.maximized = true, .fullscreen = false});
    aqr::flush_updates();
    layout();
    CHECK(state.buttons.size() == 3);
    CHECK(state.maximized);
}

TEST_CASE("widgets.client_title_bar") {
    aqr::signal title = std::string("Notes");
    aqr::signal decorated = true;
    const auto shown = aqr::window(aqr::label("Body")).title([=] { return title(); }).decorations([=] { return decorated(); });
    aqr::detail::element_access::mount(shown.root(), shown.theme());
    aqr::flush_updates();
    CHECK(!shown.root().describe().contains("title_bar"));
    aqr::detail::window_access::follow_decorations(shown, false);
    aqr::flush_updates();
    CHECK(shown.root().describe().contains(R"(title_bar("Notes"))"));
    title.set("Draft");
    aqr::flush_updates();
    CHECK(shown.root().describe().contains(R"(title_bar("Draft"))"));
    decorated.set(false);
    aqr::flush_updates();
    CHECK(!shown.root().describe().contains("title_bar"));
    decorated.set(true);
    aqr::detail::window_access::follow_decorations(shown, true);
    aqr::flush_updates();
    CHECK(!shown.root().describe().contains("title_bar"));

    const auto own = aqr::window(aqr::label("Body")).title("Notes").title_bar(aqr::label("Mine"));
    aqr::detail::element_access::mount(own.root(), own.theme());
    aqr::detail::window_access::follow_decorations(own, false);
    aqr::flush_updates();
    CHECK((!own.root().describe().contains("title_bar") && own.root().describe().contains("Mine")));
}

TEST_CASE("widgets.preferred_theme") {
    const aqr::window plain(aqr::label("Body"));
    const aqr::window own = aqr::window(aqr::label("Body")).theme(aqr::light_theme());
    CHECK(aqr::untracked(plain.theme()).colors.background.r == aqr::light_theme().colors.background.r);
    aqr::detail::apply_settings({.scheme = aqr::color_scheme::dark, .high_contrast = false, .reduced_motion = false, .text_scale = 1.5f});
    aqr::flush_updates();
    CHECK(aqr::system_preferences().dark());
    CHECK(aqr::untracked(aqr::system_preferences().text_scale) == 1.5f);
    const auto followed = aqr::untracked(plain.theme());
    CHECK(followed.colors.background.r == aqr::dark_theme().colors.background.r);
    CHECK(followed.font_size == aqr::default_theme().font_size * 1.5f);
    CHECK(aqr::untracked(own.theme()).colors.background.r == aqr::light_theme().colors.background.r);
    aqr::detail::apply_settings({});
    aqr::flush_updates();
    CHECK(!aqr::system_preferences().dark());
    CHECK(aqr::untracked(plain.theme()).font_size == aqr::default_theme().font_size);
}

TEST_CASE("widgets.system_accent_and_font") {
    const aqr::window plain(aqr::label("Body"));
    const aqr::window own = aqr::window(aqr::label("Body")).theme(aqr::light_theme());
    const aqr::window opted = aqr::window(aqr::label("Body")).theme([] { return aqr::with_system_preferences(aqr::dark_theme()); });
    const aqr::color accent = aqr::rgb(0x3daee9);
    aqr::detail::apply_settings({.text_scale = 1.5f, .accent = accent, .font = aqr::system_font{.family = "Noto Sans", .size = 12}});
    aqr::flush_updates();
    const auto followed = aqr::untracked(plain.theme());
    CHECK(followed.colors.accent == accent);
    CHECK(followed.font_family == "Noto Sans");
    CHECK(followed.font_size == 18);
    CHECK(followed.colors.accent_hover != accent);
    CHECK(followed.colors.selection != accent);
    CHECK(followed.colors.on_accent == aqr::light_theme().colors.text);
    CHECK(aqr::untracked(own.theme()).colors.accent == aqr::light_theme().colors.accent);
    const auto dark = aqr::untracked(opted.theme());
    CHECK(dark.colors.accent == accent);
    CHECK(dark.colors.background == aqr::dark_theme().colors.background);
    aqr::detail::apply_settings({.font = aqr::system_font{.family = "Inter"}});
    aqr::flush_updates();
    CHECK(aqr::untracked(plain.theme()).font_size == aqr::default_theme().font_size);
    aqr::detail::apply_settings({});
    aqr::flush_updates();
    const auto restored = aqr::untracked(plain.theme());
    CHECK(restored.colors.accent == aqr::light_theme().colors.accent);
    CHECK(restored.font_family == aqr::default_theme().font_family);
    CHECK(aqr::untracked(opted.theme()).colors.accent == aqr::dark_theme().colors.accent);
}

static bool near_color(aqr::color left, aqr::color right) {
    constexpr float tolerance = 1e-6f;
    return std::abs(left.r - right.r) <= tolerance &&
           std::abs(left.g - right.g) <= tolerance &&
           std::abs(left.b - right.b) <= tolerance &&
           std::abs(left.a - right.a) <= tolerance;
}

TEST_CASE("widgets.system_palette") {
    using aqr::rgb;
    const aqr::window plain(aqr::label("Body"));
    const aqr::window own = aqr::window(aqr::label("Body")).theme(aqr::light_theme());
    const aqr::system_palette palette{
        .active = {
            .window = rgb(0x202326),
            .view = rgb(0x141618),
            .button = rgb(0x292c30),
            .text = rgb(0xfcfcfc),
            .selection = rgb(0x3daee9),
            .link = rgb(0x1d99f3),
        },
        .inactive = {.selection = rgb(0x1e5774)},
    };
    aqr::detail::apply_settings({.scheme = aqr::color_scheme::dark, .accent = rgb(0x3daee9), .palette = palette});
    aqr::flush_updates();
    const auto followed = aqr::untracked(plain.theme());
    const auto& colors = followed.colors;
    CHECK(colors.background == rgb(0x202326));
    CHECK(colors.surface == rgb(0x141618));
    CHECK(colors.control == rgb(0x292c30));
    CHECK(colors.text == rgb(0xfcfcfc));
    CHECK(colors.selection == rgb(0x3daee9));
    CHECK(colors.link == rgb(0x1d99f3));
    CHECK(colors.error == aqr::dark_theme().colors.error);
    CHECK(colors.muted_text == aqr::dark_theme().colors.muted_text);
    CHECK(near_color(colors.control_hover, rgb(0x292c30).mix(rgb(0xfcfcfc), 0.06f)));
    CHECK(colors.border != aqr::dark_theme().colors.border);
    CHECK(colors.track != aqr::dark_theme().colors.track);
    CHECK(colors.link_hover != colors.link);
    CHECK(colors.accent_hover != colors.accent);
    CHECK(colors.selected_text == rgb(0x202326));
    CHECK((followed.inactive_colors && followed.inactive_colors->selection == rgb(0x1e5774)));
    CHECK((followed.inactive_colors && followed.inactive_colors->background == colors.background));
    CHECK(!aqr::untracked(own.theme()).inactive_colors);
    CHECK(aqr::untracked(own.theme()).colors.background == aqr::light_theme().colors.background);
    aqr::detail::apply_settings({});
    aqr::flush_updates();
    CHECK(aqr::untracked(plain.theme()).colors == aqr::light_theme().colors);
    CHECK(!aqr::untracked(plain.theme()).inactive_colors);
}

TEST_CASE("widgets.window_functions") {
    int minimized = 0;
    int toggled = 0;
    int closed = 0;
    const auto services = std::make_shared<aqr::detail::window_services>();
    services->minimize = [&] { ++minimized; };
    services->toggle_maximized = [&] { ++toggled; };
    services->close = [&] { ++closed; };
    aqr::minimize_window();
    aqr::toggle_maximize_window();
    aqr::close_window();
    CHECK(minimized == 0);
    CHECK(toggled == 0);
    CHECK(closed == 0);
    {
        const aqr::detail::input_window_scope scope(services);
        aqr::minimize_window();
        aqr::toggle_maximize_window();
        aqr::close_window();
    }
    CHECK(minimized == 1);
    CHECK(toggled == 1);
    CHECK(closed == 1);
    aqr::close_window();
    CHECK(closed == 1);
}

TEST_CASE("widgets.window_opening_size") {
    const auto content = [] { return aqr::draw(aqr::size{100, 40}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}); };
    const auto shown = aqr::window(content()).padding(aqr::insets{10, 20, 30, 40});
    aqr::detail::element_access::mount(shown.root(), shown.theme());
    aqr::flush_updates();

    using aqr::detail::opening_size;
    auto size = opening_size(shown, false, 1);
    CHECK(size.width == 800);
    CHECK(size.height == 600);
    size = opening_size(shown, true, 1);
    CHECK(size.width == 140);
    CHECK(size.height == 100);
    shown.max_size(aqr::size{120, 0});
    size = opening_size(shown, true, 1);
    CHECK(size.width == 120);
    CHECK(size.height == 100);
    shown.size(aqr::size{300, 200});
    size = opening_size(shown, true, 1);
    CHECK(size.width == 120);
    CHECK(size.height == 200);
    shown.max_size(aqr::size{}).size(aqr::size{50, 20});
    size = opening_size(shown, false, 1);
    CHECK(size.width == 140);
    CHECK(size.height == 100);
}

TEST_CASE("widgets.window_size_limits") {
    const auto content = aqr::draw(aqr::size{10, 10}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}).min_width(120).min_height(60);
    const auto shown = aqr::window(content).padding(aqr::insets{10, 20, 30, 40});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, aqr::size{300, 200}, frame);

    using aqr::detail::window_size_limits;
    auto limits = window_size_limits(shown, 1);
    CHECK(limits.min.width == 160);
    CHECK(limits.min.height == 120);
    CHECK(limits.max.width == 0);
    CHECK(limits.max.height == 0);

    aqr::signal<aqr::size> minimum(aqr::size{50, 400});
    shown.min_size(minimum).max_size(aqr::size{0, 300});
    limits = window_size_limits(shown, 1);
    CHECK(limits.min.width == 160);
    CHECK(limits.min.height == 300);
    CHECK(limits.max.width == 0);
    CHECK(limits.max.height == 300);
    minimum.set(aqr::size{-5, 10});
    limits = window_size_limits(shown, 1);
    CHECK(limits.min.width == 160);
    CHECK(limits.min.height == 120);

    aqr::signal fit = true;
    shown.fit_content(fit);
    fit.set(false);
    limits = window_size_limits(shown, 1);
    CHECK(limits.min.width == 0);
    CHECK(limits.min.height == 10);

    const auto chip = [] { return aqr::draw(aqr::size{40, 10}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}); };
    const auto wrapping = aqr::window(aqr::flow(chip(), chip(), chip()).spacing(10)).padding(aqr::insets{});
    aqr::canvas narrow(atlas, 1);
    aqr::paint_window(wrapping, aqr::size{50, 100}, narrow);
    limits = window_size_limits(wrapping, 1);
    CHECK(limits.min.width == 40);
    CHECK(limits.min.height == 10);
}

TEST_CASE("widgets.window_root_change") {
    aqr::signal source = aqr::theme{};
    aqr::button button = aqr::button("");
    const aqr::window parent =
        aqr::window(aqr::column({button}).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start))
            .size(aqr::size{200, 120})
            .theme(source);
    const aqr::window child = aqr::window(button).size(parent.size()).theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(parent, parent.size(), first);
    CHECK(!button.hit_test({100, 50}));

    aqr::canvas root(atlas, 1);
    aqr::paint_window(child, child.size(), root);
    CHECK(static_cast<bool>(button.hit_test({100, 50})));

    aqr::canvas restored(atlas, 1);
    aqr::paint_window(parent, parent.size(), restored);
    CHECK(!button.hit_test({100, 50}));
}

TEST_CASE("widgets.window_layout_after_manual_layout") {
    const auto measured = std::make_shared<measured_node>();
    const aqr::window shown = aqr::window(aqr::element(measured));
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    CHECK(measured->measures == 1);
    CHECK(measured->last_scale == 1);

    shown.content().measure(2);
    CHECK(measured->measures == 2);
    CHECK(measured->last_scale == 2);
    aqr::canvas scale(atlas, 1);
    aqr::paint_window(shown, shown.size(), scale);
    CHECK(measured->measures == 3);
    CHECK(measured->last_scale == 1);

    shown.content().arrange({0, 0, 2, 2});
    CHECK(!shown.content().hit_test({20, 20}));
    aqr::canvas bounds(atlas, 1);
    aqr::paint_window(shown, shown.size(), bounds);
    CHECK(measured->measures == 3);
    CHECK(static_cast<bool>(shown.content().hit_test({20, 20})));
}

TEST_CASE("widgets.live_theme") {
    aqr::theme initial;
    initial.colors.control = aqr::rgb(0x102030);
    initial.colors.surface = aqr::rgb(0x203040);
    aqr::signal source = initial;
    aqr::signal metrics = aqr::control_metrics{.control_padding = {2, 3, 2, 3}};
    aqr::signal caption = std::string("Go");
    int style_calls = 0;
    aqr::button button = aqr::button("");
    aqr::button custom = aqr::button("").style([&]() {
        const auto theme = aqr::current_theme();
        ++style_calls;
        auto style = aqr::resolve_style(aqr::button_style{}, theme);
        style.background = theme.colors.accent;
        return style;
    });
    const auto fixed_color = aqr::rgb(0xabcdef);
    aqr::button fixed = aqr::button("").style(aqr::button_style{.background = fixed_color});
    aqr::label plain_label = aqr::label("Go");
    aqr::label label = aqr::label([caption] { return caption(); }).style([]() {
        const auto theme = aqr::current_theme();
        return aqr::resolve_style(aqr::label_style{}, theme);
    });
    bool checked = false;
    int level = 5;
    std::string text;
    aqr::checkbox checkbox = aqr::checkbox(checked);
    aqr::slider slider = aqr::slider(level, 0, 10);
    aqr::text_input input = aqr::text_input(text);
    const auto measured = std::make_shared<measured_node>();
    aqr::window shown = aqr::window(aqr::provide(metrics, aqr::column({button, custom, fixed, plain_label, label, checkbox, slider, input, aqr::element(measured)})))
                            .size(aqr::size{500, 500})
                            .theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    const auto updates = aqr::detail::element_access::updates(shown.root());
    CHECK(measured->measures == 1);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    CHECK(style_calls == 1);
    expect_widget_color(button, atlas, 0, initial.colors.control);
    expect_widget_color(input, atlas, 0, initial.colors.surface);
    expect_widget_color(checkbox, atlas, 0, initial.colors.surface);
    expect_widget_color(slider, atlas, 0, initial.colors.track);
    expect_widget_color(slider, atlas, 2, initial.colors.accent);
    expect_widget_color(custom, atlas, 0, initial.colors.accent);
    expect_widget_color(fixed, atlas, 0, fixed_color);

    aqr::canvas repeated(atlas, 1);
    aqr::paint_window(shown, shown.size(), repeated);
    CHECK(measured->measures == 1);
    CHECK(style_calls == 1);

    source.update([](aqr::theme& theme) {
        theme.colors.control = aqr::rgb(0x304050);
        theme.colors.text = aqr::rgb(0x405060);
        theme.colors.surface = aqr::rgb(0x506070);
        theme.colors.border = aqr::rgb(0x607080);
        theme.colors.accent = aqr::rgb(0x708090);
        theme.colors.track = aqr::rgb(0x8090a0);
    });
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);
    CHECK(style_calls == 2);
    aqr::canvas colors(atlas, 1);
    aqr::paint_window(shown, shown.size(), colors);
    CHECK(measured->measures == 1);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    expect_widget_color(button, atlas, 0, source().colors.control);
    expect_widget_color(custom, atlas, 0, source().colors.accent);
    expect_widget_color(fixed, atlas, 0, fixed_color);
    expect_widget_color(input, atlas, 0, source().colors.surface);
    expect_widget_color(input, atlas, 1, source().colors.border);
    expect_widget_color(checkbox, atlas, 0, source().colors.surface);
    expect_widget_color(checkbox, atlas, 1, source().colors.border);
    expect_widget_color(slider, atlas, 0, source().colors.track);
    expect_widget_color(slider, atlas, 2, source().colors.accent);

    if (aqr::font::find(source().font_family)) {
        expect_widget_color(plain_label, atlas, 0, source().colors.text);
        expect_widget_color(label, atlas, 0, source().colors.text);
    }

    const auto old_label_size = label.measure(1);
    source.update([](aqr::theme& theme) { theme.font_size = 28; });
    metrics.update([](aqr::control_metrics& sizes) {
        sizes.control_padding = {7, 9, 11, 13};
        sizes.field_width = 250;
        sizes.checkbox_size = 25;
    });
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    aqr::canvas resized(atlas, 1);
    aqr::paint_window(shown, shown.size(), resized);
    CHECK(measured->measures == 2);
    CHECK(button.measure(1).width == 18);
    CHECK(fixed.measure(1).width == button.measure(1).width);
    expect_widget_color(fixed, atlas, 0, fixed_color);
    CHECK(slider.measure(1).width == 250);
    CHECK(input.measure(1).width == 250);
    CHECK(checkbox.measure(1).width == 25);

    if (aqr::font::find(source().font_family)) {
        CHECK(label.measure(1).height > old_label_size.height);
    }

    caption.set("Changed");
    aqr::flush_updates();
    CHECK(label.text() == "Changed");
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
}

TEST_CASE("widgets.theme_style_functions") {
    aqr::signal source = aqr::theme{};
    aqr::signal metrics = aqr::control_metrics{};
    bool checked = true;
    int level = 3;
    std::string text;
    aqr::checkbox checkbox = aqr::checkbox(checked).style([]() {
        const auto theme = aqr::current_theme();
        auto style = aqr::resolve_style(aqr::checkbox_style{}, theme);
        *style.box_size += 1;
        return style;
    });
    aqr::slider slider = aqr::slider(level, 0, 10).style([]() {
        const auto theme = aqr::current_theme();
        auto style = aqr::resolve_style(aqr::slider_style{}, theme);
        *style.width += 1;
        return style;
    });
    aqr::text_input input = aqr::text_input(text).style([]() {
        const auto theme = aqr::current_theme();
        auto style = aqr::resolve_style(aqr::text_input_style{}, theme);
        *style.width += 2;
        return style;
    });
    aqr::label label = aqr::label("Static").style([]() {
        const auto theme = aqr::current_theme();
        auto style = aqr::resolve_style(aqr::label_style{}, theme);
        style.min_width = aqr::inherited<aqr::control_metrics>().field_width + 3;
        return style;
    });
    const aqr::window shown = aqr::window(aqr::provide(metrics, aqr::column({checkbox, slider, input, label}))).theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    CHECK(checkbox.measure(1).width == metrics().checkbox_size + 1);
    CHECK(slider.measure(1).width == metrics().field_width + 1);
    CHECK(input.measure(1).width == metrics().field_width + 2);
    CHECK(label.measure(1).width == metrics().field_width + 3);
    metrics.update([](aqr::control_metrics& sizes) {
        sizes.checkbox_size += 5;
        sizes.field_width += 40;
    });
    aqr::flush_updates();
    aqr::canvas changed(atlas, 1);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(checkbox.measure(1).width == metrics().checkbox_size + 1);
    CHECK(slider.measure(1).width == metrics().field_width + 1);
    CHECK(input.measure(1).width == metrics().field_width + 2);
    CHECK(label.measure(1).width == metrics().field_width + 3);
}

TEST_CASE("widgets.themed_subtree") {
    aqr::theme initial;
    initial.colors.control = aqr::rgb(0x112233);
    aqr::signal outer = initial;
    initial.colors.control = aqr::rgb(0x445566);
    aqr::signal inner = initial;
    int inner_calls = 0;
    aqr::button outside = aqr::button("");
    aqr::button inside = aqr::button("").style([&]() {
        const auto theme = aqr::current_theme();
        ++inner_calls;
        return aqr::resolve_style(aqr::button_style{}, theme);
    });
    const aqr::window shown = aqr::window(aqr::column({
                                              outside,
                                              aqr::themed(inner, aqr::column({inside})),
                                          }))
                                  .theme(outer);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    expect_widget_color(outside, atlas, 0, outer().colors.control);
    expect_widget_color(inside, atlas, 0, inner().colors.control);
    CHECK(inner_calls == 1);

    outer.update([](aqr::theme& theme) { theme.colors.control = aqr::rgb(0x778899); });
    aqr::flush_updates();
    aqr::canvas outer_frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), outer_frame);
    expect_widget_color(outside, atlas, 0, outer().colors.control);
    expect_widget_color(inside, atlas, 0, inner().colors.control);
    CHECK(inner_calls == 1);

    inner.update([](aqr::theme& theme) { theme.colors.control = aqr::rgb(0xaabbcc); });
    aqr::flush_updates();
    aqr::canvas inner_frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), inner_frame);
    expect_widget_color(outside, atlas, 0, outer().colors.control);
    expect_widget_color(inside, atlas, 0, inner().colors.control);
    CHECK(inner_calls == 2);
}

TEST_CASE("widgets.theme_mouse_state") {
    aqr::signal source = aqr::theme{};
    int clicks = 0;
    aqr::button button = aqr::button("").on_click([&] { ++clicks; });
    const aqr::window shown = aqr::window(button).theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{20, 20};
    mouse(input, shown.content(), aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    source.update([](aqr::theme& theme) {
        theme.colors.control_pressed = aqr::rgb(0x123456);
        theme.colors.control_hover = aqr::rgb(0x234567);
    });
    aqr::flush_updates();
    aqr::canvas pressed(atlas, 1);
    aqr::paint_window(shown, shown.size(), pressed);
    expect_widget_color(button, atlas, 0, source().colors.control_pressed);
    mouse(input, shown.content(), aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 1);
    expect_widget_color(button, atlas, 0, source().colors.control_hover);
}

TEST_CASE("widgets.contextual_style_sources") {
    aqr::signal source = aqr::light_theme();
    source.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x123456); });
    aqr::signal fill = aqr::rgb(0xabcdef);
    int calls = 0;
    const auto button = aqr::button("Play").style([&] {
        ++calls;
        return aqr::button_style{.background = fill()};
    });
    const auto shown = aqr::window(button).theme(source).style([] { return aqr::window_style{}; });
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    CHECK(calls == 1);
    expect_background(button, atlas, fill());

    aqr::detail::mouse_dispatcher input;
    mouse(input, shown.content(), aqr::mouse_event_type::move, {20, 20});
    aqr::flush_updates();
    CHECK(calls == 1);
    mouse(input, shown.content(), aqr::mouse_event_type::move, {-10, -10});
    aqr::flush_updates();
    CHECK(calls == 1);
    fill.set(aqr::rgb(0x345678));
    aqr::flush_updates();
    CHECK(calls == 2);
    expect_background(button, atlas, fill());

    button.style([&]() {
        const auto theme = aqr::current_theme();
        ++calls;
        return aqr::button_style{.background = theme.colors.accent};
    });
    CHECK(calls == 3);
    expect_background(button, atlas, source().colors.accent);
    fill.set(aqr::rgb(0x567890));
    aqr::flush_updates();
    CHECK(calls == 3);
    source.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x789abc); });
    aqr::flush_updates();
    CHECK(calls == 4);
    expect_background(button, atlas, source().colors.accent);
}

TEST_CASE("widgets.current_theme_scopes") {
    aqr::signal outer = aqr::light_theme();
    aqr::signal inner = aqr::dark_theme();
    aqr::signal other = aqr::light_theme();
    outer.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x123456); });
    inner.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x345678); });
    other.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x567890); });
    std::optional<aqr::read_only_signal<aqr::theme>> saved_outer;
    std::optional<aqr::read_only_signal<aqr::theme>> saved_inner;
    const auto first = aqr::button("Outer").style([&] {
        saved_outer = aqr::current_theme_signal();
        return aqr::button_style{.background = (*saved_outer)().colors.accent};
    });
    const auto second = aqr::button("Inner").style([&] {
        saved_inner = aqr::current_theme_signal();
        return aqr::button_style{.background = (*saved_inner)().colors.accent};
    });
    const auto third = aqr::button("Other").style([] {
        return aqr::button_style{.background = aqr::current_theme().colors.accent};
    });
    const auto shown = aqr::window(aqr::column(first, aqr::themed(inner, second))).theme(outer);
    const auto another = aqr::window(third).theme(other);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), frame);
    aqr::canvas other_frame(atlas, 1);
    aqr::paint_window(another, another.size(), other_frame);
    expect_background(first, atlas, outer().colors.accent);
    expect_background(second, atlas, inner().colors.accent);
    expect_background(third, atlas, other().colors.accent);
    STATIC_REQUIRE((std::same_as<decltype(aqr::current_theme()), aqr::theme>));
    STATIC_REQUIRE((std::same_as<decltype(aqr::current_theme_signal()), aqr::read_only_signal<aqr::theme>>));
    CHECK(aqr::current_theme().colors == aqr::default_theme().colors);

    outer.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x789abc); });
    inner.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0xabcdef); });
    aqr::flush_updates();
    expect_background(first, atlas, outer().colors.accent);
    expect_background(second, atlas, inner().colors.accent);
    expect_background(third, atlas, other().colors.accent);
    REQUIRE(saved_outer.has_value());
    REQUIRE(saved_inner.has_value());
    CHECK((*saved_outer)().colors.accent == outer().colors.accent);
    CHECK((*saved_inner)().colors.accent == inner().colors.accent);
    CHECK(aqr::current_theme().colors == aqr::default_theme().colors);
}

// Containers mounted under an inert ancestor once skipped mounting their children, which then
// took the default theme instead of the one around them.
TEST_CASE("widgets.inert_containers_mount_children") {
    aqr::theme inner = aqr::dark_theme();
    inner.colors.accent = aqr::rgb(0x345678);
    std::map<std::string, aqr::color> seen;
    const auto probe = [&](std::string name) {
        return aqr::label(name).style([&seen, name] {
            seen[name] = aqr::current_theme().colors.accent;
            return aqr::label_style{};
        });
    };
    const auto tabs = aqr::tabs(0, aqr::tab("Tab", [=] { return aqr::element(probe("tab page")); })).style([&seen] {
        seen["tab"] = aqr::current_theme().colors.accent;
        return aqr::tabs_style{};
    });
    const auto content = aqr::column(
        tabs, aqr::group_box("Group", probe("group box")), aqr::scroll_view(probe("scroll view")).height(40), aqr::split_row(probe("split start"), probe("split end"))
    );
    const auto shown = aqr::window(aqr::column(aqr::themed(inner, content)).inert(true)).theme(aqr::light_theme());
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {400, 400}, frame);

    for (const std::string name : {"tab", "tab page", "group box", "scroll view", "split start", "split end"}) {
        CAPTURE(name);
        REQUIRE(seen.contains(name));
        CHECK(seen.at(name) == inner.colors.accent);
    }
}

TEST_CASE("widgets.current_theme_inactive_and_lifetime") {
    aqr::theme initial = aqr::light_theme();
    initial.colors.accent = aqr::rgb(0x123456);
    initial.inactive_colors = initial.colors;
    initial.inactive_colors->accent = aqr::rgb(0xabcdef);
    aqr::signal source = initial;
    std::optional<aqr::read_only_signal<aqr::theme>> saved;
    std::weak_ptr<aqr::detail::node> lifetime;
    {
        const auto button = aqr::button("Play").style([&]() {
            saved = aqr::current_theme_signal();
            return aqr::button_style{.background = (*saved)().colors.accent};
        });
        const auto shown = aqr::window(button).theme(source);
        lifetime = aqr::detail::element_access::node_of(button);
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, shown.size(), frame);
        expect_background(button, atlas, initial.colors.accent);
        aqr::detail::set_window_active(shown.content(), false);
        aqr::flush_updates();
        expect_background(button, atlas, initial.inactive_colors->accent);
        REQUIRE(saved.has_value());
        CHECK((*saved)().colors.accent == initial.inactive_colors->accent);

        aqr::color observed;
        aqr::effect tracked([&] { observed = (*saved)().colors.accent; });
        aqr::detail::set_window_active(shown.content(), true);
        aqr::flush_updates();
        CHECK(observed == initial.colors.accent);
    }
    CHECK(lifetime.expired());
    source.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x345678); });
    aqr::flush_updates();
    REQUIRE(saved.has_value());
    CHECK((*saved)().colors.accent == source().colors.accent);
    CHECK(aqr::current_theme().colors == aqr::default_theme().colors);
}

TEST_CASE("widgets.current_theme_nested_callbacks") {
    aqr::theme outer = aqr::light_theme();
    aqr::theme inner = aqr::dark_theme();
    outer.colors.accent = aqr::rgb(0x123456);
    inner.colors.accent = aqr::rgb(0xabcdef);
    const auto first = aqr::button("Outer");
    const auto second = aqr::button("Inner");
    const auto shown = aqr::window(first).theme(outer);
    const auto another = aqr::window(second).theme(inner);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), frame);
    aqr::canvas other_frame(atlas, 1);
    aqr::paint_window(another, another.size(), other_frame);

    first.style([&] {
        CHECK(aqr::current_theme().colors.accent == outer.colors.accent);
        second.style([&] {
            CHECK(aqr::current_theme().colors.accent == inner.colors.accent);
            return aqr::button_style{};
        });
        CHECK(aqr::current_theme().colors.accent == outer.colors.accent);
        return aqr::button_style{};
    });
    CHECK(aqr::current_theme().colors == aqr::default_theme().colors);

    CHECK_ABORTS(second.style([]() -> aqr::button_style { throw std::runtime_error("Style callback"); }));
}

TEST_CASE("widgets.button_click_callback_aborts") {
    const auto button = aqr::button("Throw").on_click([] { throw std::runtime_error("Button callback"); });
    CHECK_ABORTS(button.click());
}

TEST_CASE("widgets.current_theme_window_style") {
    aqr::signal source = aqr::dark_theme();
    const auto shown = aqr::window(aqr::label("Window")).theme(source).style([] {
        return aqr::window_style{.background = aqr::current_theme().colors.accent};
    });
    CHECK(shown.style().background == source().colors.accent);
    source.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x123456); });
    aqr::flush_updates();
    CHECK(shown.style().background == source().colors.accent);
    CHECK(aqr::current_theme().colors == aqr::default_theme().colors);
}

TEST_CASE("widgets.theme_binding_lifetime") {
    aqr::signal source = aqr::theme{};
    int calls = 0;
    std::weak_ptr<aqr::detail::node> lifetime;
    {
        const aqr::window shown = aqr::window(aqr::button("").style([&]() {
                                      const auto theme = aqr::current_theme();
                                      ++calls;
                                      return aqr::resolve_style(aqr::button_style{}, theme);
                                  })).theme(source);
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, shown.size(), frame);
        lifetime = shown.content().hit_test({20, 20});
        CHECK(!lifetime.expired());
        CHECK(calls == 1);
        source.update([](aqr::theme& theme) { theme.font_size += 1; });
    }
    CHECK(lifetime.expired());
    aqr::flush_updates();
    CHECK(calls == 1);
}

TEST_CASE("widgets.theme_source_replacement") {
    aqr::theme initial;
    initial.colors.control = aqr::rgb(0x112233);
    aqr::signal old_source = initial;
    initial.colors.control = aqr::rgb(0x445566);
    aqr::signal new_source = initial;
    int calls = 0;
    aqr::button button = aqr::button("").style([&]() {
        const auto theme = aqr::current_theme();
        ++calls;
        return aqr::resolve_style(aqr::button_style{}, theme);
    });
    aqr::window shown = aqr::window(button).theme(old_source);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    CHECK(calls == 1);
    expect_widget_color(button, atlas, 0, old_source().colors.control);

    old_source.update([](aqr::theme& theme) { theme.colors.control = aqr::rgb(0x778899); });
    shown.theme(new_source);
    aqr::canvas replaced(atlas, 1);
    aqr::paint_window(shown, shown.size(), replaced);
    CHECK(calls == 2);
    expect_widget_color(button, atlas, 0, new_source().colors.control);

    old_source.update([](aqr::theme& theme) { theme.colors.control = aqr::rgb(0xaabbcc); });
    aqr::flush_updates();
    CHECK(calls == 2);
    expect_widget_color(button, atlas, 0, new_source().colors.control);

    new_source.update([](aqr::theme& theme) { theme.colors.control = aqr::rgb(0xddeeff); });
    aqr::flush_updates();
    CHECK(calls == 3);
    aqr::canvas changed(atlas, 1);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(calls == 3);
    expect_widget_color(button, atlas, 0, new_source().colors.control);
}

TEST_CASE("widgets.theme_callback_removes_widget") {
    aqr::signal source = aqr::theme{};
    aqr::window shown = aqr::window(aqr::element{}).theme(source);
    std::weak_ptr<aqr::detail::node> lifetime;
    int calls = 0;
    shown.content(aqr::button("").style([&]() {
        const auto theme = aqr::current_theme();
        ++calls;

        if (calls == 2) {
            shown.content({});
            CHECK(!lifetime.expired());
        }

        return aqr::resolve_style(aqr::button_style{}, theme);
    }));
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), frame);
    lifetime = shown.content().hit_test({20, 20});
    CHECK(!lifetime.expired());

    source.update([](aqr::theme& theme) { theme.font_size += 1; });
    aqr::flush_updates();
    CHECK(calls == 2);
    CHECK(shown.content().describe() == "empty");
    CHECK(lifetime.expired());

    source.update([](aqr::theme& theme) { theme.font_size += 1; });
    aqr::flush_updates();
    CHECK(calls == 2);
}

TEST_CASE("widgets.label_callback_removes_widget") {
    aqr::signal source = 0;
    aqr::window shown = aqr::window(aqr::element{});
    std::weak_ptr<aqr::detail::node> lifetime;
    int calls = 0;
    shown.content(aqr::label([&] {
        ++calls;
        const int value = source();

        if (value == 1) {
            shown.content({});
            CHECK(!lifetime.expired());
        }

        return std::format("Value {}", value);
    }));
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), frame);
    lifetime = shown.content().hit_test({20, 20});
    CHECK(!lifetime.expired());

    source.set(1);
    aqr::flush_updates();
    CHECK(calls == 2);
    CHECK(shown.content().describe() == "empty");
    CHECK(lifetime.expired());

    source.set(2);
    aqr::flush_updates();
    CHECK(calls == 2);
}

TEST_CASE("widgets.button_text_updates") {
    aqr::signal value = 0;
    int calls = 0;
    aqr::button button = aqr::button([&] {
        ++calls;
        return value() == 0 ? "Start" : "Stop the operation";
    });
    const auto measured = std::make_shared<measured_node>();
    const aqr::window shown = aqr::window(aqr::column({button, aqr::element(measured)}));
    CHECK(calls == 1);
    CHECK(button.describe() == R"(button("Start"))");

    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    const auto updates = aqr::detail::element_access::updates(shown.root());
    CHECK(measured->measures == 1);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);

    value.set(1);
    value.set(2);
    CHECK(calls == 1);
    CHECK(button.describe() == R"(button("Start"))");
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    aqr::flush_updates();
    CHECK(calls == 2);
    CHECK(button.describe() == R"(button("Stop the operation"))");
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);

    aqr::canvas changed(atlas, 1);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(measured->measures == 2);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);

    value.set(3);
    aqr::flush_updates();
    CHECK(calls == 3);
    CHECK(button.describe() == R"(button("Stop the operation"))");
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    aqr::canvas repeated(atlas, 1);
    aqr::paint_window(shown, shown.size(), repeated);
    CHECK(measured->measures == 2);
}

TEST_CASE("widgets.button_text_mouse_state") {
    aqr::signal count = 0;
    aqr::button_style style;
    style.background = aqr::rgb(0x112233);
    style.hover_background = aqr::rgb(0x445566);
    style.pressed_background = aqr::rgb(0x778899);
    aqr::button button = aqr::button([count] {
                             return std::format("Count {}", count());
                         }).on_click([count] {
                               count += 1;
                           }).style(style);
    button.measure(1);
    button.arrange({10, 20, 180, 30});
    const aqr::point inside{40, 30};
    const auto node = button.hit_test(inside);
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher input;

    mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    expect_background(button, atlas, *style.pressed_background);
    count.set(1);
    aqr::flush_updates();
    CHECK(button.describe() == R"(button("Count 1"))");
    CHECK(button.hit_test(inside) == node);
    expect_background(button, atlas, *style.pressed_background);

    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(count() == 2);
    CHECK(button.describe() == R"(button("Count 1"))");
    aqr::flush_updates();
    CHECK(button.describe() == R"(button("Count 2"))");
    CHECK(button.hit_test(inside) == node);
    expect_background(button, atlas, *style.hover_background);

    button.click();
    aqr::flush_updates();
    CHECK(count() == 3);
    CHECK(button.describe() == R"(button("Count 3"))");
}

TEST_CASE("widgets.button_text_style_functions") {
    aqr::signal caption = std::string("Start");
    aqr::signal source = aqr::theme{};
    const auto fixed_color = aqr::rgb(0x123456);
    aqr::button fixed =
        aqr::button([caption] { return caption(); }).style(aqr::button_style{.background = fixed_color});
    aqr::button themed = aqr::button([caption] { return caption(); }).style([]() {
        const auto theme = aqr::current_theme();
        auto style = aqr::resolve_style(aqr::button_style{}, theme);
        style.background = theme.colors.accent;
        return style;
    });
    const aqr::window shown = aqr::window(aqr::column({fixed, themed})).theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    expect_background(fixed, atlas, fixed_color);
    expect_background(themed, atlas, source().colors.accent);

    caption.set("Stop");
    source.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0xabcdef); });
    aqr::flush_updates();
    aqr::canvas changed(atlas, 1);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(fixed.describe() == R"(button("Stop"))");
    CHECK(themed.describe() == R"(button("Stop"))");
    expect_background(fixed, atlas, fixed_color);
    expect_background(themed, atlas, source().colors.accent);
}

TEST_CASE("widgets.button_text_function_objects") {
    aqr::signal caption = std::string("Start");
    std::function<std::string()> text = [caption] { return caption(); };
    std::function<aqr::button_style()> style = []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::button_style{}, source); };
    const std::array buttons{
        aqr::button(text),
        aqr::button(text).style(aqr::button_style{}),
        aqr::button(text).style(style),
    };

    for (const auto& button : buttons) {
        CHECK(button.describe() == R"(button("Start"))");
    }

    caption.set("Stop");
    aqr::flush_updates();

    for (const auto& button : buttons) {
        CHECK(button.describe() == R"(button("Stop"))");
    }

    aqr::button empty = aqr::button(std::string{}).style(aqr::button_style{});
    CHECK(empty.describe() == R"(button(""))");
}

TEST_CASE("widgets.button_text_binding_lifetime") {
    aqr::signal source = 0;
    int calls = 0;
    {
        aqr::button button = aqr::button([&] {
            ++calls;
            return std::format("Value {}", source());
        });
        source.set(1);
    }
    aqr::flush_updates();
    CHECK(calls == 1);

    aqr::window shown = aqr::window(aqr::element{});
    std::weak_ptr<aqr::detail::node> lifetime;
    shown.content(aqr::button([&] {
        ++calls;
        const int value = source();

        if (value == 2) {
            shown.content({});
            CHECK(!lifetime.expired());
        }

        return std::format("Value {}", value);
    }));
    shown.content().arrange({10, 20, 80, 30});
    lifetime = shown.content().hit_test({40, 30});
    CHECK(!lifetime.expired());

    source.set(2);
    aqr::flush_updates();
    CHECK(calls == 3);
    CHECK(shown.content().describe() == "empty");
    CHECK(lifetime.expired());

    source.set(3);
    aqr::flush_updates();
    CHECK(calls == 3);
}

TEST_CASE("widgets.mouse_paint") {
    int clicks = 0;
    aqr::button_style style;
    style.background = aqr::rgb(0x112233);
    style.hover_background = aqr::rgb(0x445566);
    style.pressed_background = aqr::rgb(0x778899);
    aqr::button button = aqr::button("").on_click([&] { ++clicks; }).style(style);
    button.arrange({10, 20, 80, 30});
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{40, 30};
    const aqr::point outside{100, 60};

    expect_background(button, atlas, *style.background);
    mouse(input, button, aqr::mouse_event_type::move, inside);
    expect_background(button, atlas, *style.hover_background);
    mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    expect_background(button, atlas, *style.pressed_background);
    mouse(input, button, aqr::mouse_event_type::move, outside);
    expect_background(button, atlas, *style.background);
    mouse(input, button, aqr::mouse_event_type::move, inside);
    expect_background(button, atlas, *style.pressed_background);
    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    expect_background(button, atlas, *style.hover_background);
    mouse(input, button, aqr::mouse_event_type::leave, inside);
    expect_background(button, atlas, *style.background);
    mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, button, aqr::mouse_event_type::cancel, inside);
    expect_background(button, atlas, *style.background);

    mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, button, aqr::mouse_event_type::move, outside);
    mouse(input, button, aqr::mouse_event_type::cancel, outside);
    expect_background(button, atlas, *style.background);
    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 1);
}

TEST_CASE("widgets.mouse_repaint") {
    aqr::button button = aqr::button("Go").on_click([] {});
    button.arrange({10, 20, 80, 30});
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{40, 30};
    const aqr::point outside{100, 60};

    CHECK(input.dispatch(button, {.type = aqr::mouse_event_type::move, .position = inside}));
    CHECK(!input.dispatch(button, {.type = aqr::mouse_event_type::move, .position = inside}));
    CHECK(!input.dispatch(button, {.type = aqr::mouse_event_type::scroll, .position = inside, .scroll = {0, 1}}));
    CHECK(!input.dispatch(
        button, {.type = aqr::mouse_event_type::press, .position = inside, .button = aqr::mouse_button::right}
    ));
    CHECK(!input.dispatch(
        button, {.type = aqr::mouse_event_type::release, .position = inside, .button = aqr::mouse_button::right}
    ));
    CHECK(input.dispatch(
        button, {.type = aqr::mouse_event_type::press, .position = inside, .button = aqr::mouse_button::left}
    ));
    CHECK(!input.dispatch(button, {.type = aqr::mouse_event_type::move, .position = inside}));
    CHECK(input.dispatch(
        button, {.type = aqr::mouse_event_type::release, .position = inside, .button = aqr::mouse_button::left}
    ));
    CHECK(!input.dispatch(
        button, {.type = aqr::mouse_event_type::release, .position = inside, .button = aqr::mouse_button::left}
    ));
    CHECK(input.dispatch(button, {.type = aqr::mouse_event_type::move, .position = outside}));
    CHECK(!input.dispatch(button, {.type = aqr::mouse_event_type::move, .position = outside}));
    CHECK(!input.dispatch(button, {.type = aqr::mouse_event_type::cancel, .position = outside}));
}

TEST_CASE("widgets.mouse_callback_lifetime") {
    int clicks = 0;
    aqr::element root;
    root = aqr::button("Clear").on_click([&] {
        ++clicks;
        root = {};
    });
    root.arrange({10, 20, 80, 30});
    const aqr::point inside{40, 30};
    const std::weak_ptr<aqr::detail::node> lifetime = root.hit_test(inside);
    aqr::detail::mouse_dispatcher input;

    click_at(input, root, inside);
    CHECK(clicks == 1);
    CHECK(root.describe() == "empty");
    CHECK(lifetime.expired());
    click_at(input, root, inside);
    mouse(input, root, aqr::mouse_event_type::cancel, inside);
    CHECK(clicks == 1);
}

TEST_CASE("widgets.mouse_signal") {
    aqr::signal count = 0;
    aqr::label text = aqr::label([&] { return std::format("Clicked {} times", count()); });
    aqr::button button = aqr::button("Go").on_click([&] { count += 1; });
    button.arrange({10, 20, 80, 30});
    aqr::detail::mouse_dispatcher input;
    click_at(input, button, {40, 30});
    CHECK(text.text() == "Clicked 0 times");
    aqr::flush_updates();
    CHECK(text.text() == "Clicked 1 times");
}

TEST_CASE("widgets.when_transition") {
    using namespace std::chrono_literals;
    aqr::signal open = false;
    int made = 0;
    std::optional<aqr::animated<float>> progress;
    std::optional<aqr::text_button> inside;
    const auto conditional = aqr::when(open, [&](aqr::animated<float> shown) {
                                 ++made;
                                 progress = shown;
                                 inside = aqr::button("Inside");
                                 return aqr::layer(*inside).opacity(shown).height_factor(shown);
                             }).transition(aqr::tween{.duration = 100ms, .curve = aqr::linear});
    const aqr::window shown = aqr::window(aqr::column(conditional, aqr::button("After")).alignment(aqr::main_alignment::start)).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    const auto paint = [&] {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {200, 200}, frame);
    };
    paint();
    const auto t0 = std::chrono::steady_clock::time_point{} + 4h;
    const auto step = [&](std::chrono::milliseconds at) {
        aqr::advance_animations(t0 + at);
        aqr::flush_updates();
        paint();
    };

    open.set(true);
    aqr::flush_updates();
    CHECK((made == 1 && progress && (*progress)() == 0));
    step(0ms);
    step(50ms);
    CHECK((*progress)() == 0.5f);
    step(100ms);
    CHECK((*progress)() == 1);
    CHECK(!aqr::animations_running());
    const auto node = aqr::detail::element_access::node_of(*inside);
    const auto bounds = node->bounds();
    const aqr::point center{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    CHECK(shown.root().hit_test(center) == node);
    node->focus();
    CHECK(node->has_focus());

    open.set(false);
    aqr::flush_updates();
    CHECK((shown.root().describe().contains("Inside") && !node->has_focus()));
    CHECK(shown.root().hit_test(center) != node);
    step(200ms);
    step(250ms);
    CHECK((*progress)() == 0.5f);
    open.set(true);
    aqr::flush_updates();
    step(300ms);
    step(325ms);
    CHECK(made == 1);
    CHECK((*progress)() == 0.625f);
    step(400ms);
    CHECK(shown.root().hit_test(center) == node);

    open.set(false);
    aqr::flush_updates();
    step(500ms);
    step(600ms);
    CHECK((!shown.root().describe().contains("Inside") && !aqr::animations_running()));
}

TEST_CASE("widgets.when_lazy_factories") {
    aqr::signal visible = false;
    int factories = 0;
    std::weak_ptr<measured_node> lifetime;
    const auto conditional = aqr::when(visible, [&] {
        ++factories;
        auto child = std::make_shared<measured_node>();
        lifetime = child;
        return aqr::element(std::move(child));
    });
    CHECK(factories == 0);
    auto size = conditional.measure(1);
    CHECK(size.width == 0);
    CHECK(size.height == 0);
    CHECK(factories == 0);

    visible.set(true);
    CHECK(factories == 0);
    aqr::flush_updates();
    CHECK(factories == 1);
    size = conditional.measure(1);
    CHECK(size.width == 10);
    CHECK(size.height == 10);
    CHECK(!lifetime.expired());

    visible.set(false);
    visible.set(true);
    aqr::flush_updates();
    CHECK(factories == 1);
    CHECK(!lifetime.expired());

    visible.set(false);
    aqr::flush_updates();
    CHECK(lifetime.expired());
    size = conditional.measure(1);
    CHECK(size.width == 0);
    CHECK(size.height == 0);
    visible.set(true);
    aqr::flush_updates();
    CHECK(factories == 2);
}

TEST_CASE("widgets.when_factory_precedence") {
    aqr::signal visible = true;
    int factories = 0;
    const auto conditional = aqr::when(visible, [&](aqr::animated<float> progress = aqr::animated<float>(1.0f)) {
        ++factories;
        CHECK(progress() == 1);
        return aqr::label("Visible");
    });
    conditional.measure(1);
    CHECK(factories == 1);
    visible.set(false);
    aqr::flush_updates();
    CHECK(conditional.describe() == "when[empty]");
    visible.set(true);
    aqr::flush_updates();
    CHECK(factories == 2);
}

TEST_CASE("widgets.when_fixed_predicate") {
    int fixed_factories = 0;
    const auto fixed = aqr::when(true, [&] {
        ++fixed_factories;
        return aqr::label("Fixed");
    });
    CHECK(fixed_factories == 0);
    fixed.measure(1);
    fixed.measure(1);
    CHECK(fixed_factories == 1);
    CHECK(fixed.describe().find("Fixed") != std::string::npos);
}

TEST_CASE("widgets.when_predicate_dependencies") {
    aqr::signal value = 1;
    aqr::signal setup_value = 10;
    aqr::signal text_value = 20;
    int predicates = 0;
    int factories = 0;
    int texts = 0;
    const auto conditional = aqr::when(
        [&] {
            ++predicates;
            return value() > 0;
        },
        [&] {
            ++factories;
            CHECK(setup_value() >= 10);
            return aqr::label([&] {
                ++texts;
                return std::to_string(text_value());
            });
        }
    );
    conditional.measure(1);
    CHECK(predicates == 1);
    CHECK(factories == 1);
    CHECK(texts == 1);

    setup_value.set(11);
    aqr::flush_updates();
    CHECK(predicates == 1);
    CHECK(factories == 1);
    CHECK(texts == 1);

    text_value.set(21);
    aqr::flush_updates();
    CHECK(predicates == 1);
    CHECK(factories == 1);
    CHECK(texts == 2);
    CHECK(conditional.describe().find("21") != std::string::npos);

    value.set(2);
    aqr::flush_updates();
    CHECK(predicates == 2);
    CHECK(factories == 1);
    CHECK(texts == 2);
    value.set(0);
    aqr::flush_updates();
    CHECK(predicates == 3);
    CHECK(factories == 1);
    text_value.set(22);
    aqr::flush_updates();
    CHECK(texts == 2);

    value.set(1);
    aqr::flush_updates();
    CHECK(predicates == 4);
    CHECK(factories == 2);
    CHECK(texts == 3);
    CHECK(conditional.describe().find("22") != std::string::npos);
}

TEST_CASE("widgets.when_otherwise_replacement") {
    aqr::signal visible = false;
    int true_factories = 0;
    std::array<int, 3> false_factories{};
    const auto conditional =
        aqr::when(visible, [&] {
            ++true_factories;
            return aqr::label("True");
        }).otherwise([&] {
            ++false_factories[0];
            return aqr::label("First");
        });
    CHECK(true_factories == 0);
    CHECK(false_factories[0] == 0);
    conditional.measure(1);
    CHECK(false_factories == std::array{1, 0, 0});
    CHECK(conditional.describe().find("First") != std::string::npos);

    const auto copy = conditional.otherwise([&] {
        ++false_factories[1];
        return aqr::label("Second");
    });
    aqr::flush_updates();
    conditional.measure(1);
    CHECK(false_factories == std::array{1, 1, 0});
    CHECK(conditional.describe() == copy.describe());
    CHECK(conditional.describe().find("Second") != std::string::npos);

    visible.set(true);
    aqr::flush_updates();
    CHECK(true_factories == 1);
    conditional.otherwise([&] {
        ++false_factories[2];
        return aqr::label("Third");
    });
    aqr::flush_updates();
    CHECK(true_factories == 1);
    CHECK(false_factories == std::array{1, 1, 0});
    visible.set(false);
    aqr::flush_updates();
    CHECK(false_factories == std::array{1, 1, 1});
    CHECK(conditional.describe().find("Third") != std::string::npos);
}

TEMPLATE_TEST_CASE("widgets.when_container_spacing", "", aqr::row, aqr::column) {
    using Container = TestType;

    constexpr bool horizontal = std::same_as<Container, aqr::row>;
    aqr::signal visible = false;
    const aqr::element first(std::make_shared<measured_node>());
    const aqr::element last(std::make_shared<measured_node>());
    const auto conditional = aqr::when(visible, [] {
        return aqr::element(std::make_shared<measured_node>());
    });
    const auto content = Container(first, conditional, last).spacing(8);
    auto size = content.measure(1);
    CHECK(size.width == (horizontal ? 28 : 10));
    CHECK(size.height == (horizontal ? 10 : 28));
    content.arrange({0, 0, size.width, size.height});
    const aqr::point last_position = horizontal ? aqr::point{19, 1} : aqr::point{1, 19};
    CHECK(content.hit_test(last_position) == last.hit_test(last_position));
    CHECK(static_cast<bool>(content.hit_test(last_position)));

    visible.set(true);
    aqr::flush_updates();
    size = content.measure(1);
    CHECK(size.width == (horizontal ? 46 : 10));
    CHECK(size.height == (horizontal ? 10 : 46));
    content.arrange({0, 0, size.width, size.height});
    const aqr::point moved_position = horizontal ? aqr::point{37, 1} : aqr::point{1, 37};
    CHECK(content.hit_test(moved_position) == last.hit_test(moved_position));
    CHECK(static_cast<bool>(content.hit_test(moved_position)));

    visible.set(false);
    aqr::flush_updates();
    size = content.measure(1);
    CHECK(size.width == (horizontal ? 28 : 10));
    CHECK(size.height == (horizontal ? 10 : 28));

    const auto empty = Container(conditional, aqr::when(false, [] { return aqr::label("Hidden"); })).spacing(8);
    size = empty.measure(1);
    CHECK(size.width == 0);
    CHECK(size.height == 0);

    struct zero_size_node : measured_node {
        aqr::size natural_size(float) override { return {}; }
    };
    const auto zero_size = Container(first, aqr::element(std::make_shared<zero_size_node>()), last).spacing(8);
    size = zero_size.measure(1);
    CHECK((horizontal ? size.width : size.height) == 36);
}

TEST_CASE("widgets.when_nested_layout") {
    aqr::signal visible = false;
    const auto nested = aqr::when(true, [visible] {
        return aqr::themed(aqr::default_theme(), aqr::when(visible, [] {
                               return aqr::element(std::make_shared<measured_node>());
                           }));
    });
    const auto content = aqr::row(
                             aqr::element(std::make_shared<measured_node>()),
                             aqr::themed(aqr::default_theme(), nested),
                             aqr::element(std::make_shared<measured_node>())
    )
                             .spacing(8);
    CHECK(content.measure(1).width == 28);
    visible.set(true);
    aqr::flush_updates();
    CHECK(content.measure(1).width == 46);
    visible.set(false);
    aqr::flush_updates();
    CHECK(content.measure(1).width == 28);
}

TEST_CASE("widgets.when_theme_and_updates") {
    aqr::signal visible = false;
    aqr::signal source = aqr::light_theme();
    int factories = 0;
    int styles = 0;
    float font_size = 0;
    const auto conditional = aqr::when(visible, [&] {
        ++factories;
        return aqr::label("Themed").style([&]() {
            const auto current = aqr::current_theme();
            ++styles;
            font_size = current.font_size;
            auto style = aqr::resolve_style(aqr::label_style{}, current);
            style.min_width = current.font_size * 10;
            return style;
        });
    });
    const auto shown = aqr::window(conditional).theme(source);
    aqr::glyph_atlas atlas;
    const auto paint = [&] {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, shown.size(), frame);
        return frame.instances().size();
    };
    paint();
    const auto updates = aqr::detail::element_access::updates(conditional);
    CHECK(factories == 0);
    CHECK(styles == 0);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);

    source.update([](aqr::theme& current) { current.font_size = 27; });
    aqr::flush_updates();
    CHECK(styles == 0);
    visible.set(true);
    aqr::flush_updates();
    CHECK(factories == 1);
    CHECK(styles == 1);
    CHECK(font_size == 27);
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    paint();
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    CHECK(conditional.measure(1).width >= 250);

    source.update([](aqr::theme& current) { current.font_size = 31; });
    aqr::flush_updates();
    CHECK(factories == 1);
    CHECK(styles == 2);
    CHECK(font_size == 31);
    aqr::signal replacement = aqr::dark_theme();
    shown.theme(replacement);
    paint();
    CHECK(factories == 1);
    CHECK(styles == 3);
    CHECK(font_size == replacement().font_size);

    visible.set(false);
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    CHECK(paint() == 0);
    replacement.update([](aqr::theme& current) { current.font_size += 1; });
    aqr::flush_updates();
    CHECK(styles == 3);
}

TEST_CASE("widgets.when_retained_mouse_capture") {
    aqr::signal visible = true;
    int clicks = 0;
    const auto retained = aqr::button("Retained").on_click([&] { ++clicks; });
    const auto conditional = aqr::when(visible, [retained] { return retained; });
    conditional.measure(1);
    conditional.arrange({10, 20, 80, 30});
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{40, 30};
    mouse(input, conditional, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    visible.set(false);
    aqr::flush_updates();
    CHECK(!conditional.hit_test(inside));
    mouse(input, conditional, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 0);

    visible.set(true);
    aqr::flush_updates();
    conditional.measure(1);
    conditional.arrange({10, 20, 80, 30});
    click_at(input, conditional, inside);
    CHECK(clicks == 1);

    mouse(input, conditional, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    visible.set(false);
    aqr::flush_updates();
    visible.set(true);
    aqr::flush_updates();
    conditional.measure(1);
    conditional.arrange({10, 20, 80, 30});
    mouse(input, conditional, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 1);
    click_at(input, conditional, inside);
    CHECK(clicks == 2);
}

TEST_CASE("widgets.when_retained_child_updates") {
    aqr::signal visible = true;
    aqr::signal text = 0;
    aqr::signal source = aqr::light_theme();
    int styles = 0;
    const auto retained = aqr::label([text] { return std::to_string(text()); })
                              .style([&]() {
                                  const auto current = aqr::current_theme();
                                  ++styles;
                                  return aqr::resolve_style(aqr::label_style{}, current);
                              });
    const auto conditional = aqr::when(visible, [retained] { return retained; });
    const auto shown = aqr::window(conditional).theme(source);
    aqr::glyph_atlas atlas;
    const auto paint = [&] {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, shown.size(), frame);
    };
    paint();
    CHECK(styles == 1);
    visible.set(false);
    aqr::flush_updates();
    paint();
    const auto updates = aqr::detail::element_access::updates(conditional);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);

    text.set(1);
    source.update([](aqr::theme& current) { current.font_size += 1; });
    aqr::flush_updates();
    CHECK(retained.text() == "1");
    CHECK(styles == 1);
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);

    visible.set(true);
    aqr::flush_updates();
    paint();
    CHECK(styles == 2);
    CHECK(conditional.describe().find("1") != std::string::npos);
}

TEST_CASE("widgets.when_binding_lifetime") {
    aqr::signal visible = true;
    aqr::signal text = 0;
    int predicates = 0;
    int texts = 0;
    {
        const auto conditional = aqr::when(
            [&] {
                ++predicates;
                return visible();
            },
            [&] {
                return aqr::label([&] {
                    ++texts;
                    return std::to_string(text());
                });
            }
        );
        conditional.measure(1);
        CHECK(predicates == 1);
        CHECK(texts == 1);
        visible.set(false);
        text.set(1);
    }
    aqr::flush_updates();
    CHECK(predicates == 1);
    CHECK(texts == 1);
}

TEST_CASE("widgets.when_otherwise_replaces_itself") {
    std::array<int, 4> factories{};
    std::optional<aqr::when> conditional;
    conditional.emplace(aqr::when(false, [] { return aqr::label("True"); }).otherwise([&] {
        ++factories[0];
        conditional->otherwise([&] {
            ++factories[1];
            return aqr::label("Second");
        });
        return aqr::label("First");
    }));
    conditional->measure(1);
    CHECK(factories == std::array{1, 1, 0, 0});
    CHECK(conditional->describe().find("Second") != std::string::npos);

    conditional->otherwise([&] {
        ++factories[2];
        conditional->otherwise([&] {
            ++factories[3];
            return aqr::label("Fourth");
        });
        return aqr::label("Third");
    });
    CHECK(factories == std::array{1, 1, 1, 1});
    CHECK(conditional->describe().find("Fourth") != std::string::npos);
    conditional->measure(1);
    CHECK(factories == std::array{1, 1, 1, 1});
}

TEST_CASE("widgets.when_reentrant_initial_mount") {
    aqr::theme theme = aqr::dark_theme();
    theme.font_size = 27;
    aqr::signal source = theme;
    int predicates = 0;
    int factories = 0;
    int styles = 0;
    float font_size = 0;
    std::optional<aqr::when> conditional;
    conditional.emplace(aqr::when([&] {
            ++predicates;
            return true; }, [&] {
            ++factories;
            aqr::detail::element_access::mount(*conditional, source);
            return aqr::label("Mounted").style([&]() { const auto current = aqr::current_theme();
                ++styles;
                font_size = current.font_size;
                return aqr::resolve_style(aqr::label_style{}, current);
            }); }));
    conditional->measure(1);
    CHECK(predicates == 1);
    CHECK(factories == 1);
    CHECK(styles == 1);
    CHECK(font_size == 27);
    conditional->measure(1);
    CHECK(predicates == 1);
    CHECK(factories == 1);
    CHECK(styles == 1);

    source.update([](aqr::theme& current) { current.font_size = 31; });
    aqr::flush_updates();
    CHECK(predicates == 1);
    CHECK(factories == 1);
    CHECK(styles == 2);
    CHECK(font_size == 31);
}

TEST_CASE("widgets.when_mouse_callback_unmounts_target") {
    struct input_node : measured_node {
        std::function<void(aqr::mouse_event_type)> callback;
        std::array<int, 3> calls{};

        bool on_mouse(const aqr::mouse_event& event) override {
            if (event.type == aqr::mouse_event_type::press) {
                ++calls[0];
            }

            if (event.type == aqr::mouse_event_type::move) {
                ++calls[1];
            }

            if (event.type == aqr::mouse_event_type::release) {
                ++calls[2];
            }

            callback(event.type);
            return true;
        }
    };

    for (const auto removal_event : {aqr::mouse_event_type::enter, aqr::mouse_event_type::press}) {
        aqr::signal visible = true;
        const auto retained = std::make_shared<input_node>();
        retained->callback = [visible, removal_event](aqr::mouse_event_type event) {
            if (event != removal_event) {
                return;
            }

            visible.set(false);
            aqr::flush_updates();
        };
        const auto conditional = aqr::when(visible, [retained] { return aqr::element(retained); });
        conditional.measure(1);
        conditional.arrange({10, 20, 80, 30});
        aqr::detail::mouse_dispatcher input;
        const aqr::point inside{40, 30};
        mouse(input, conditional, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
        CHECK(!conditional.hit_test(inside));
        mouse(input, conditional, aqr::mouse_event_type::move, inside);
        mouse(input, conditional, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
        CHECK(retained->calls == std::array{removal_event == aqr::mouse_event_type::press ? 1 : 0, 0, 0});
    }
}

TEST_CASE("widgets.label_reactive_updates") {
    aqr::signal count = 0;
    int formats = 0;
    aqr::label text = aqr::label([&] {
        ++formats;
        return std::format("Clicked {} times", count());
    });
    aqr::button clicker = aqr::button("Click me").on_click([&] { count += 1; });
    CHECK(formats == 1);

    clicker.click();
    aqr::flush_updates();
    CHECK(formats == 2);
    CHECK(text.text() == "Clicked 1 times");

    clicker.click();
    clicker.click();
    aqr::flush_updates();
    CHECK(formats == 3);
    CHECK(text.text() == "Clicked 3 times");
}

TEST_CASE("widgets.window_paint_layout") {
    aqr::glyph_atlas atlas;
    bool checked = true;
    int level = 3;
    std::string name = "World";
    const aqr::window shown = aqr::window(
                                  aqr::column(
                                      {
                                          aqr::label("Hello"),
                                          aqr::button("Go").on_click([] {}),
                                          aqr::row({aqr::checkbox(checked), aqr::slider(level, 0, 10), aqr::text_input(name)}).spacing(8),
                                      }
                                  )
                                      .spacing(4)
    )
                                  .title("Test")
                                  .size(aqr::size{400, 300})
                                  .style(aqr::window_style{.background = {}, .padding = aqr::insets::uniform(16)});

    aqr::canvas frame(atlas, 2);
    aqr::paint_window(shown, shown.size(), frame);
    CHECK(frame.instances().size() > 10);

    for (const aqr::draw_instance& drawn : frame.instances()) {
        CHECK(drawn.rect[0] >= 32);
        CHECK(drawn.rect[1] >= 32);
    }
}

TEST_CASE("widgets.draw_tracks_paint") {
    aqr::glyph_atlas atlas;
    aqr::signal fill = aqr::rgb(0xff0000);
    aqr::signal width = 40.f;
    int paints = 0;
    const aqr::window shown = aqr::window(
        aqr::draw([=] { return aqr::size{width(), 20}; }, [&, fill](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
            ++paints;
            target.fill_rounded_rect(bounds, 4, fill()); })
    );
    const auto updates = aqr::detail::element_access::updates(shown.root());
    CHECK(shown.content().describe() == "draw(40x20)");

    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, {200, 100}, first);
    CHECK(paints == 1);
    CHECK(first.instances().size() == 1);
    CHECK(!updates->needs_paint);
    CHECK(!updates->needs_layout);

    fill.set(aqr::rgb(0x00ff00));
    aqr::flush_updates();
    CHECK(paints == 1);
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);
    aqr::canvas second(atlas, 1);
    aqr::paint_window(shown, {200, 100}, second);
    CHECK(paints == 2);

    width.set(60);
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    CHECK(shown.content().describe() == "draw(60x20)");
}

aqr::image solid_image(int width, int height) {
    return aqr::image::from_rgba(width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 255));
}

TEST_CASE("widgets.picture_fit") {
    const auto wide = solid_image(40, 20);
    const auto fit = [&](aqr::rect area, aqr::image_fit mode) { return aqr::detail::fit_image(wide, area, mode); };

    const auto contain = fit({0, 0, 20, 20}, aqr::image_fit::contain);
    CHECK(same_rect(contain.destination, {0, 5, 20, 10}));
    CHECK(same_rect(contain.source, {0, 0, 40, 20}));
    const auto cover = fit({0, 0, 20, 20}, aqr::image_fit::cover);
    CHECK(same_rect(cover.destination, {0, 0, 20, 20}));
    CHECK(same_rect(cover.source, {10, 0, 20, 20}));
    const auto fill = fit({0, 0, 20, 20}, aqr::image_fit::fill);
    CHECK(same_rect(fill.destination, {0, 0, 20, 20}));
    CHECK(same_rect(fill.source, {0, 0, 40, 20}));
    const auto none = fit({0, 0, 60, 10}, aqr::image_fit::none);
    CHECK(same_rect(none.destination, {10, 0, 40, 10}));
    CHECK(same_rect(none.source, {0, 5, 40, 10}));
    const auto smaller = fit({0, 0, 100, 100}, aqr::image_fit::scale_down);
    CHECK(same_rect(smaller.destination, {30, 40, 40, 20}));
    CHECK(same_rect(smaller.source, {0, 0, 40, 20}));

    const auto dense = aqr::detail::fit_image(wide.with_scale(2), {0, 0, 10, 10}, aqr::image_fit::cover);
    CHECK(same_rect(dense.destination, {0, 0, 10, 10}));
    CHECK(same_rect(dense.source, {10, 0, 20, 20}));
}

TEST_CASE("widgets.picture_updates") {
    aqr::glyph_atlas atlas;
    aqr::signal shown = solid_image(40, 20);
    const aqr::window window = aqr::window(aqr::picture(shown).fit(aqr::image_fit::none).style(aqr::picture_style{.corner_radius = 4}));
    const auto updates = aqr::detail::element_access::updates(window.root());
    CHECK(window.content().describe() == "picture(40x20)");
    CHECK(aqr::picture(solid_image(40, 20).with_scale(2)).measure(1).width == 20);

    aqr::canvas first(atlas, 1);
    aqr::paint_window(window, {200, 100}, first);
    CHECK(first.instances().size() == 1);
    CHECK(first.images().size() == 1);

    if (first.instances().size() == 1) {
        CHECK(first.instances()[0].shape[2] == aqr::detail::kind_image);
        CHECK(first.instances()[0].shape[0] == 4);
        CHECK(first.instances()[0].rect[2] == 40);
        CHECK(first.instances()[0].rect[3] == 20);
    }

    shown.set(solid_image(40, 20));
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);
    aqr::canvas second(atlas, 1);
    aqr::paint_window(window, {200, 100}, second);
    shown.set(solid_image(10, 10));
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    CHECK(window.content().describe() == "picture(10x10)");

    aqr::signal sized = solid_image(40, 20);
    const aqr::window fixed = aqr::window(aqr::picture(sized).size(aqr::size{30, 30}).fit(aqr::image_fit::fill));
    const auto fixed_updates = aqr::detail::element_access::updates(fixed.root());
    aqr::canvas third(atlas, 1);
    aqr::paint_window(fixed, {200, 100}, third);
    CHECK(third.instances().size() == 1);
    CHECK(aqr::picture(sized).size(aqr::size{30, 30}).measure(1).width == 30);
    sized.set(solid_image(10, 10));
    aqr::flush_updates();
    CHECK(fixed_updates->needs_paint);
    CHECK(!fixed_updates->needs_layout);

    aqr::signal fit = aqr::image_fit::contain;
    const aqr::window fitted = aqr::window(aqr::picture(solid_image(40, 20)).fit(fit));
    const auto fitted_updates = aqr::detail::element_access::updates(fitted.root());
    aqr::canvas fourth(atlas, 1);
    aqr::paint_window(fitted, {200, 100}, fourth);
    fit.set(aqr::image_fit::none);
    aqr::flush_updates();
    CHECK(fitted_updates->needs_paint);
    CHECK(!fitted_updates->needs_layout);
}

TEST_CASE("widgets.picture_svg") {
    const auto document = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10"><rect width="20" height="10"/></svg>)");

    if (!document) {
        return;
    }

    aqr::glyph_atlas atlas;
    aqr::signal shown = *document;
    const aqr::window window = aqr::window(aqr::picture(shown).fit(aqr::image_fit::none));
    CHECK(window.content().describe() == "picture(svg 20x10)");
    CHECK(aqr::picture(*document).measure(1).width == 20);

    aqr::canvas frame(atlas, 2);
    aqr::paint_window(window, {200, 100}, frame);
    CHECK(frame.images().size() == 1);
    CHECK(frame.images()[0].width() == 40);
    CHECK(frame.images()[0].height() == 20);

    if (!frame.instances().empty()) {
        CHECK(frame.instances()[0].rect[2] == 40);
    }

    aqr::canvas covered(atlas, 1);
    aqr::paint_window(
        aqr::window(aqr::picture(*document).size(aqr::size{10, 10}).fit(aqr::image_fit::cover)).padding(aqr::insets::uniform(16)), {42, 42}, covered
    );
    CHECK(covered.images().size() == 1);
    CHECK(covered.images()[0].width() == 20);
    CHECK(covered.images()[0].height() == 10);

    if (!covered.instances().empty()) {
        CHECK(covered.instances()[0].rect[2] == 10);
        CHECK(covered.instances()[0].data[0] == 0.25f);
        CHECK(covered.instances()[0].data[2] == 0.5f);
    }
}

std::optional<aqr::svg_document> check_icon() {
    auto parsed = aqr::svg_document::parse(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><polyline points="5 12.5 10 17.5 19 7" fill="none" stroke="#000" stroke-width="2"/></svg>)"
    );

    if (!parsed) {
        return std::nullopt;
    }

    return *std::move(parsed);
}

TEST_CASE("widgets.icon") {
    const auto parsed = check_icon();

    if (!parsed) {
        return;
    }

    const aqr::svg_document& check = *parsed;

    aqr::glyph_atlas atlas;
    aqr::signal fill = aqr::rgb(0xff0000);
    const aqr::window shown = aqr::window(aqr::icon(check).style([fill]() { return aqr::icon_style{.fill = fill()}; }));
    const auto updates = aqr::detail::element_access::updates(shown.root());
    CHECK(shown.content().describe() == "icon(svg 24x24)");
    CHECK(aqr::icon(check).measure(1).width == aqr::default_theme().icon_size);
    CHECK(aqr::icon(check).style(aqr::icon_style{.size = 24}).measure(1).height == 24);

    aqr::canvas frame(atlas, 2);
    aqr::paint_window(shown, {200, 100}, frame);
    const auto drawn = frame.instances();
    CHECK(!drawn.empty());
    CHECK(frame.images().empty());
    CHECK(std::ranges::all_of(drawn, [](const auto& band) { return band.shape[2] == aqr::detail::kind_path && band.color[0] == 1 && band.color[1] == 0; }));
    const auto [left, right] = std::ranges::minmax(drawn | std::views::transform([](const auto& band) { return band.rect[0]; }));
    CHECK((!drawn.empty() && std::ranges::all_of(drawn, [&](const auto& band) { return band.rect[0] + band.rect[2] <= left + 32; }) && right > left));

    fill.set(aqr::rgb(0x0000ff));
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);

    aqr::canvas own_colors(atlas, 1);
    aqr::paint_window(aqr::window(aqr::icon(check).style(aqr::icon_style{.tinted = false})), {100, 100}, own_colors);
    CHECK((!own_colors.instances().empty() && own_colors.instances()[0].shape[2] == aqr::detail::kind_path && own_colors.instances()[0].color[0] == 0));

    aqr::canvas raster(atlas, 1);
    aqr::paint_window(aqr::window(aqr::icon(solid_image(8, 4))), {100, 100}, raster);
    CHECK(raster.instances().size() == 1);
    CHECK(raster.instances()[0].rect[2] == 16);
    CHECK(raster.instances()[0].rect[3] == 8);
}

TEST_CASE("widgets.button_icon") {
    const auto parsed = check_icon();

    if (!parsed) {
        return;
    }

    const aqr::svg_document& check = *parsed;
    const aqr::theme& theme = aqr::default_theme();
    const aqr::control_metrics metrics;
    const float plain = aqr::button("Add").measure(1).width;
    CHECK(aqr::button("Add").icon(check).measure(1).width == plain + theme.icon_size + metrics.icon_spacing);
    CHECK(aqr::button("").icon(check).measure(1).width == theme.icon_size + metrics.control_padding.start + metrics.control_padding.end);
    CHECK(aqr::button("").icon(check).measure(1).height == theme.icon_size + metrics.control_padding.top + metrics.control_padding.bottom);
    CHECK(aqr::button("").icon(check).style(aqr::button_style{.icon = {.size = 32}}).measure(1).height == 32 + metrics.control_padding.top + metrics.control_padding.bottom);

    const auto close = aqr::icon_button(check, "Close");
    CHECK(close.measure(1).width == aqr::button("").icon(check).measure(1).width);
    const auto& tip = aqr::detail::element_access::node_of(close)->tooltip();
    CHECK((tip && tip->text && tip->text() == "Close"));

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(aqr::window(aqr::button("Add").icon(check)), {200, 100}, frame);
    const auto icons = std::ranges::count_if(frame.instances(), [](const auto& instance) { return instance.shape[2] == aqr::detail::kind_path; });
    CHECK(icons > 0);
    CHECK(frame.images().empty());
    const auto drawn = std::ranges::find_if(frame.instances(), [](const auto& instance) { return instance.shape[2] == aqr::detail::kind_path; });
    const aqr::color text = theme.colors.text;
    CHECK(drawn != frame.instances().end());
    CHECK(drawn->color[0] == text.r);
    CHECK(drawn->color[2] == text.b);
}

TEST_CASE("widgets.button_icon_source_dependencies") {
    const aqr::signal shown = solid_image(4, 4);
    int runs = 0;
    const auto button = aqr::button("Play").icon([&] {
        ++runs;
        return shown();
    });
    button.arrange({0, 0, 80, 30});
    CHECK(runs == 1);

    aqr::detail::mouse_dispatcher input;
    mouse(input, button, aqr::mouse_event_type::move, {10, 10});
    aqr::flush_updates();
    CHECK(runs == 1);
    mouse(input, button, aqr::mouse_event_type::press, {10, 10}, aqr::mouse_button::left);
    aqr::flush_updates();
    CHECK(runs == 1);

    shown.set(solid_image(8, 4));
    aqr::flush_updates();
    CHECK(runs == 2);
    button.icon(solid_image(4, 4));
    shown.set(solid_image(2, 2));
    aqr::flush_updates();
    CHECK(runs == 2);
}

TEST_CASE("widgets.button_state_icon") {
    const auto normal = solid_image(4, 4);
    const auto hot = solid_image(8, 4);
    const auto down = solid_image(4, 8);
    const auto off = solid_image(2, 2);
    int runs = 0;
    aqr::widget_state seen;
    const aqr::signal<bool> disabled(false);
    aqr::button button = aqr::button("Play");
    const auto state_source = button.observe_state();
    button.icon([&, state_source] {
              const auto& state = state_source();
              ++runs;
              seen = state;

              if (state.disabled) {
                  return off;
              }

              if (state.pressed) {
                  return down;
              }

              return state.hovered ? hot : normal;
          })
        .disabled(disabled);
    button.arrange({0, 0, 80, 30});
    CHECK(runs == 1);
    CHECK(!seen.hovered);

    aqr::detail::mouse_dispatcher input;
    mouse(input, button, aqr::mouse_event_type::move, {10, 10});
    aqr::flush_updates();
    CHECK(runs == 2);
    CHECK(seen.hovered);
    CHECK(!seen.pressed);
    mouse(input, button, aqr::mouse_event_type::press, {10, 10}, aqr::mouse_button::left);
    aqr::flush_updates();
    CHECK(runs == 3);
    CHECK(seen.pressed);
    mouse(input, button, aqr::mouse_event_type::release, {10, 10}, aqr::mouse_button::left);
    aqr::flush_updates();
    CHECK(runs == 4);
    CHECK(!seen.pressed);
    aqr::flush_updates();
    CHECK(runs == 4);

    disabled.set(true);
    aqr::flush_updates();
    CHECK(seen.disabled);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(aqr::window(button), {200, 100}, frame);
    CHECK(frame.images().size() == 1);
    CHECK(frame.images()[0].width() == 2);

    const auto close = aqr::icon_button(normal, "Close");
    const auto close_state = close.observe_state();
    close.icon([=] { return close_state().hovered ? hot : normal; });
    CHECK(close.measure(1).width == aqr::button("").icon(normal).measure(1).width);
}

TEST_CASE("widgets.picture_loading") {
    const auto state = std::make_shared<aqr::detail::load_state<aqr::image>>();
    const aqr::loading<aqr::image> load(state);
    const auto shown = aqr::picture(load);
    const auto drawn = aqr::icon(load);
    CHECK(shown.describe() == "picture(empty)");
    CHECK(drawn.describe() == "icon(empty)");
    state->result.set(solid_image(4, 2));
    aqr::flush_updates();
    CHECK(shown.describe() == "picture(4x2)");
    state->result.set(std::unexpected(std::string("broken")));
    aqr::flush_updates();
    CHECK(shown.describe() == "picture(empty)");
}

TEST_CASE("widgets.picture_placeholder") {
    aqr::glyph_atlas atlas;
    aqr::canvas plain(atlas, 1);
    aqr::paint_window(aqr::window(aqr::picture(aqr::image{}).size(aqr::size{20, 20})), {100, 100}, plain);
    CHECK(plain.instances().empty());

    aqr::canvas filled(atlas, 1);
    aqr::paint_window(aqr::window(aqr::picture(aqr::image{}).size(aqr::size{20, 20}).style(aqr::picture_style{.placeholder = aqr::rgb(0x808080)})), {100, 100}, filled);
    CHECK(filled.instances().size() == 1);
    CHECK(filled.images().empty());
    CHECK(aqr::picture(aqr::image{}).describe() == "picture(empty)");
}

TEST_CASE("widgets.draw_animated_paint") {
    using namespace std::chrono_literals;
    aqr::glyph_atlas atlas;
    aqr::animated<float> offset = 0.f;
    float painted = -1;
    const aqr::window shown = aqr::window(
        aqr::draw(aqr::size{100, 20}, [&, offset](aqr::canvas&, aqr::rect, const aqr::theme&) { painted = offset(); })
    );
    const auto updates = aqr::detail::element_access::updates(shown.root());
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, {200, 100}, first);

    const auto t0 = std::chrono::steady_clock::time_point{} + 1h;
    offset.animate_to(10, aqr::tween{.duration = 100ms, .curve = aqr::linear});
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 50ms);
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);
    aqr::canvas second(atlas, 1);
    aqr::paint_window(shown, {200, 100}, second);
    CHECK(painted == 5);
    aqr::advance_animations(t0 + 100ms);
}

TEST_CASE("widgets.draw_mouse") {
    std::vector<aqr::mouse_event_type> seen;
    int clicks = 0;
    aqr::draw area = aqr::draw(aqr::size{40, 20}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {})
                         .on_mouse([&](const aqr::mouse_event& event, aqr::rect bounds) {
                             seen.push_back(event.type);
                             CHECK(bounds.x == 10);
                             CHECK(bounds.width == 40);

                             if (event.type == aqr::mouse_event_type::release) {
                                 ++clicks;
                             }

                             return event.type == aqr::mouse_event_type::press;
                         });
    area.arrange({10, 10, 40, 20});
    aqr::detail::mouse_dispatcher input;

    mouse(input, area, aqr::mouse_event_type::press, {20, 20}, aqr::mouse_button::left);
    mouse(input, area, aqr::mouse_event_type::release, {100, 100}, aqr::mouse_button::left);
    CHECK(clicks == 1);
    CHECK(std::ranges::contains(seen, aqr::mouse_event_type::enter));
}

TEST_CASE("widgets.layer_opacity") {
    aqr::glyph_atlas atlas;
    aqr::signal opacity = 0.5f;
    int draws = 0;
    const aqr::window shown = aqr::window(
        aqr::layer(aqr::draw(aqr::size{40, 20}, [&draws](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
            ++draws;
            target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff0000));
        })).opacity(opacity)
    );
    const auto updates = aqr::detail::element_access::updates(shown.root());
    CHECK(shown.content().describe() == "layer[draw(40x20)]");

    aqr::canvas kept(atlas, 1);
    aqr::paint_window(shown, {200, 100}, kept);
    CHECK(kept.instances().size() == 1);
    CHECK(kept.instances()[0].color[3] == 1);
    CHECK(kept.opacity() == 1);
    const std::size_t layer = static_cast<std::size_t>(kept.instances()[0].offset[2]);
    CHECK(layer > 0);
    CHECK(kept.layer_table()[layer].offset[2] == 0.5f);
    const int painted = draws;

    opacity.set(0.25f);
    aqr::flush_updates();
    CHECK(updates->needs_composite);
    CHECK(!updates->needs_paint);
    CHECK(!updates->needs_layout);
    CHECK(aqr::detail::composite_layers(*updates, kept));
    CHECK(!updates->needs_composite);
    CHECK(draws == painted);
    CHECK(kept.instances().size() == 1);
    CHECK(kept.layer_table()[layer].offset[2] == 0.25f);

    opacity.set(0);
    aqr::flush_updates();
    CHECK(!aqr::detail::composite_layers(*updates, kept));
    aqr::canvas hidden(atlas, 1);
    aqr::paint_window(shown, {200, 100}, hidden);
    CHECK(hidden.instances().empty());
    CHECK(!updates->needs_composite);

    opacity.set(1);
    aqr::flush_updates();
    CHECK(!aqr::detail::composite_layers(*updates, hidden));
}

TEST_CASE("widgets.layer_translation") {
    aqr::glyph_atlas atlas;
    aqr::signal offset = aqr::point{};
    int draws = 0;
    aqr::rect drawn;
    const auto content = aqr::draw(aqr::size{40, 20}, [&](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
        ++draws;
        drawn = bounds;
        target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff0000));
    });
    const aqr::window shown = aqr::window(aqr::column(aqr::layer(content).translate(offset)).alignment(aqr::main_alignment::start)).padding(aqr::insets{});
    const auto updates = aqr::detail::element_access::updates(shown.root());
    const auto held = aqr::detail::element_access::node_of(content);

    aqr::canvas kept(atlas, 1);
    aqr::paint_window(shown, {200, 100}, kept);
    const std::size_t layer = static_cast<std::size_t>(kept.instances()[0].offset[2]);
    CHECK(drawn.x == 0);
    CHECK(drawn.y == 0);
    CHECK(draws == 1);

    offset.set(aqr::point{30, 10});
    aqr::flush_updates();
    CHECK(updates->needs_composite);
    CHECK(!updates->needs_paint);
    CHECK(!updates->needs_layout);
    CHECK(held->bounds().x == 30);
    CHECK(held->bounds().y == 10);
    CHECK(shown.root().hit_test({35, 15}) == held);
    CHECK(shown.root().hit_test({5, 5}) != held);
    CHECK(aqr::detail::composite_layers(*updates, kept));
    auto layer_table = kept.layer_table();
    const auto& moved = layer_table[layer];
    CHECK(moved.offset[0] == 30);
    CHECK(moved.offset[1] == 10);
    CHECK(draws == 1);

    aqr::canvas painted(atlas, 1);
    aqr::paint_window(shown, {200, 100}, painted);
    CHECK(drawn.x == 30);
    CHECK(drawn.y == 10);
    CHECK(draws == 2);
    CHECK(painted.layer_table()[layer].offset[0] == 0);
    offset.set(aqr::point{20, 10});
    aqr::flush_updates();
    CHECK(aqr::detail::composite_layers(*updates, painted));
    CHECK(painted.layer_table()[layer].offset[0] == -10);
}

TEST_CASE("widgets.layer_holds_native_views") {
    aqr::glyph_atlas atlas;
    const auto record = std::make_shared<fake_child_surface::record>();
    aqr::signal offset = aqr::point{};
    aqr::signal opacity = 1.0f;
    aqr::signal turned = aqr::transform{};
    const auto view = aqr::native_view();
    const aqr::window shown = aqr::window(aqr::layer(view).translate(offset).opacity(opacity).transform(turned));
    aqr::canvas first(atlas, 2);
    aqr::paint_window(shown, {400, 300}, first);

    const auto updates = aqr::detail::element_access::updates(shown.root());
    updates->services = std::make_shared<aqr::detail::window_services>();
    updates->services->create_child_surface = [&]() -> std::expected<aqr::native_child_surface, std::string> {
        return aqr::detail::make_child_surface(std::make_unique<fake_child_surface>(record));
    };
    aqr::canvas kept(atlas, 2);
    aqr::paint_window(shown, {400, 300}, kept);
    CHECK(record->shown);

    opacity.set(0.5f);
    aqr::flush_updates();
    CHECK(aqr::detail::composite_layers(*updates, kept));

    offset.set(aqr::point{10, 0});
    aqr::flush_updates();
    CHECK(!aqr::detail::composite_layers(*updates, kept));
    aqr::canvas moved(atlas, 2);
    aqr::paint_window(shown, {400, 300}, moved);
    CHECK(record->placed.back().x == aqr::detail::element_access::node_of(view)->bounds().x);

    // Wayland subsurfaces cannot rotate.
    turned.set(aqr::transform{}.rotate(0.3f));
    aqr::flush_updates();
    CHECK(!aqr::detail::composite_layers(*updates, moved));
    aqr::canvas rotated(atlas, 2);
    aqr::paint_window(shown, {400, 300}, rotated);
    CHECK(!record->shown);

    turned.set(aqr::transform{});
    aqr::flush_updates();
    aqr::canvas upright(atlas, 2);
    aqr::paint_window(shown, {400, 300}, upright);
    CHECK(record->shown);
}

TEST_CASE("widgets.layer_translation_input") {
    aqr::glyph_atlas atlas;
    aqr::signal offset = aqr::point{};
    int clicks = 0;
    const auto pressed = aqr::button("Go").on_click([&] { ++clicks; });
    const aqr::window shown = aqr::window(aqr::column(aqr::layer(pressed).translate(offset)).alignment(aqr::main_alignment::start)).padding(aqr::insets{});
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {300, 200}, frame);
    const auto before = aqr::detail::element_access::node_of(pressed)->bounds();

    offset.set(aqr::point{100, 50});
    aqr::flush_updates();
    aqr::detail::mouse_dispatcher input;
    click_at(input, shown.root(), {before.x + 5, before.y + 5});
    CHECK(clicks == 0);
    click_at(input, shown.root(), {before.x + 105, before.y + 55});
    CHECK(clicks == 1);
}

TEST_CASE("widgets.layer_transform") {
    aqr::glyph_atlas atlas;
    aqr::signal shown_transform = aqr::transform{}.scale(0.5f);
    int draws = 0;
    std::vector<aqr::point> pressed;
    const auto content = aqr::draw(aqr::size{40, 20}, [&](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
                             ++draws;
                             target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff0000));
                         }).on_mouse([&](const aqr::mouse_event& event, aqr::rect bounds) {
        if (event.type == aqr::mouse_event_type::press) {
            pressed.push_back({event.position.x - bounds.x, event.position.y - bounds.y});
        }

        return true;
    });
    const aqr::window shown =
        aqr::window(aqr::column(aqr::layer(content).transform(shown_transform)).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start))
            .padding(aqr::insets{});
    const auto updates = aqr::detail::element_access::updates(shown.root());
    const auto held = aqr::detail::element_access::node_of(content);

    aqr::canvas kept(atlas, 1);
    aqr::paint_window(shown, {200, 100}, kept);
    CHECK(held->bounds().x == 0);
    CHECK(held->bounds().width == 40);
    CHECK(draws == 1);

    const aqr::rect window_bounds = held->to_window(held->bounds());
    CHECK(window_bounds.x == 10);
    CHECK(window_bounds.y == 5);
    CHECK(window_bounds.width == 20);
    CHECK(window_bounds.height == 10);
    CHECK(shown.root().hit_test({2, 2}) != held);
    CHECK(shown.root().hit_test({12, 6}) == held);
    aqr::detail::mouse_dispatcher input;
    click_at(input, shown.root(), {2, 2});
    CHECK(pressed.empty());
    click_at(input, shown.root(), {12, 6});
    CHECK(pressed.size() == 1);
    CHECK(pressed[0].x == 4);
    CHECK(pressed[0].y == 2);

    shown_transform.set(aqr::transform{}.scale(2));
    aqr::flush_updates();
    CHECK(updates->needs_composite);
    CHECK(!updates->needs_paint);
    CHECK(!updates->needs_layout);
    CHECK(aqr::detail::composite_layers(*updates, kept));
    CHECK(draws == 1);
    const std::size_t layer = static_cast<std::size_t>(kept.instances()[0].offset[2]);
    auto layer_table = kept.layer_table();
    const auto& table = layer_table[layer];
    CHECK(table.axes[0] == 2);
    CHECK(table.offset[0] == -20);
    CHECK(table.offset[1] == -10);
    click_at(input, shown.root(), {55, 25});
    CHECK(pressed.size() == 2);
    CHECK(pressed[1].x == 37.5f);
    CHECK(pressed[1].y == 17.5f);
}

TEST_CASE("widgets.layer_caret") {
    aqr::glyph_atlas atlas;
    aqr::signal scaled = aqr::transform{};
    const auto field = aqr::text_input(aqr::signal<std::string>(std::string("text")));
    const aqr::window shown = aqr::window(aqr::column(aqr::layer(field).transform(scaled)).alignment(aqr::main_alignment::start)).padding(aqr::insets{});
    const auto updates = aqr::detail::element_access::updates(shown.root());
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {300, 200}, frame);
    aqr::detail::set_focus(*updates, aqr::detail::element_access::node_of(field));
    const auto upright = aqr::detail::input_method_state(shown.root());

    scaled.set(aqr::transform{}.scale(2));
    aqr::flush_updates();
    const auto doubled = aqr::detail::input_method_state(shown.root());
    CHECK((upright && doubled && upright->caret.height > 0));
    CHECK((upright && doubled && std::abs(doubled->caret.height - (2 * upright->caret.height)) < 0.01f));
}

TEST_CASE("widgets.layer_height_factor") {
    aqr::glyph_atlas atlas;
    aqr::signal factor = 0.5f;
    aqr::rect content_bounds;
    aqr::rect below_bounds;
    const aqr::layer top = aqr::layer(aqr::draw(aqr::size{40, 20}, [&](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
                               content_bounds = bounds;
                               target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff0000));
                           })).height_factor(factor);
    const aqr::window shown = aqr::window(
                                  aqr::column(top, aqr::draw(aqr::size{40, 20}, [&](aqr::canvas&, aqr::rect bounds, const aqr::theme&) { below_bounds = bounds; }))
                                      .alignment(aqr::main_alignment::start)
    )
                                  .padding(aqr::insets{});
    const auto updates = aqr::detail::element_access::updates(shown.root());

    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {200, 100}, frame);
    CHECK(content_bounds.y == 0);
    CHECK(content_bounds.height == 20);
    CHECK(below_bounds.y == 10);
    CHECK((frame.batches().size() == 1 && frame.batches()[0].clip && frame.batches()[0].clip->height == 10));
    CHECK(top.hit_test({20, 5}) != nullptr);
    CHECK(top.hit_test({20, 15}) == nullptr);

    factor.set(1);
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    aqr::canvas full(atlas, 1);
    aqr::paint_window(shown, {200, 100}, full);
    CHECK(below_bounds.y == 20);
    CHECK(!full.batches()[0].clip);

    const auto clipped = top.clip();
    aqr::canvas opted(atlas, 1);
    aqr::paint_window(shown, {200, 100}, opted);
    CHECK((opted.batches()[0].clip && opted.batches()[0].clip->height == 20));

    factor.set(-1);
    aqr::flush_updates();
    aqr::canvas collapsed(atlas, 1);
    aqr::paint_window(shown, {200, 100}, collapsed);
    CHECK(below_bounds.y == 0);
    CHECK(collapsed.instances().empty());
}

template <class T>
concept has_box_methods = requires(T value) {
    value.margin(aqr::insets{});
    value.padding(aqr::insets{});
};

TEST_CASE("widgets.separator") {
    const auto across = aqr::separator();
    const auto column = aqr::column(aqr::label("Above"), across, aqr::label("Below"));
    CHECK(column.describe() == R"(column(0)[label("Above"), separator, label("Below")])");
    const auto size = column.measure(1);
    column.arrange({0, 0, 200, size.height});
    const auto line = aqr::detail::element_access::node_of(across)->bounds();
    CHECK(line.width == 200);
    CHECK(line.height == 1);

    const auto upright = aqr::separator(aqr::axis::vertical).style(aqr::separator_style{.stroke = aqr::rgb(0xff0000), .width = 3});
    const auto row = aqr::row(aqr::label("Left"), upright, aqr::label("Right"));
    CHECK(upright.describe() == "separator(vertical)");
    row.measure(1);
    row.arrange({0, 0, 300, 40});
    const auto bar = aqr::detail::element_access::node_of(upright)->bounds();
    CHECK(bar.width == 3);
    CHECK(bar.height == 40);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    upright.paint(frame);
    CHECK(frame.instances().size() == 1);
    CHECK(frame.instances()[0].color[0] == 1);
    CHECK(frame.instances()[0].rect[3] == 40);
}

TEST_CASE("widgets.margin_and_padding") {
    aqr::glyph_atlas atlas;
    aqr::signal space = aqr::insets{4, 2, 6, 8};
    aqr::rect margin_bounds;
    aqr::rect padding_bounds;
    aqr::rect below_bounds;
    const auto spaced = aqr::draw(aqr::size{40, 20}, [&](aqr::canvas&, aqr::rect bounds, const aqr::theme&) {
                            margin_bounds = bounds;
                        }).margin(space);
    const auto padded = aqr::draw(aqr::size{40, 20}, [&](aqr::canvas&, aqr::rect bounds, const aqr::theme&) {
                            padding_bounds = bounds;
                        }).padding(aqr::insets{4, 2, 6, 8});
    const aqr::window shown = aqr::window(
                                  aqr::column(spaced, padded, aqr::draw(aqr::size{40, 20}, [&](aqr::canvas&, aqr::rect bounds, const aqr::theme&) { below_bounds = bounds; }))
                                      .alignment(aqr::main_alignment::start)
                                      .cross_alignment(aqr::cross_alignment::start)
    )
                                  .padding(aqr::insets{});
    const auto updates = aqr::detail::element_access::updates(shown.root());
    CHECK(spaced.measure(1).width == 50);
    CHECK(spaced.measure(1).height == 30);
    CHECK(padded.measure(1).width == 50);
    CHECK(padded.measure(1).height == 30);

    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {200, 100}, frame);
    CHECK(margin_bounds.x == 4);
    CHECK(margin_bounds.y == 2);
    CHECK(margin_bounds.width == 40);
    CHECK(margin_bounds.height == 20);
    CHECK(padding_bounds.x == 4);
    CHECK(padding_bounds.y == 32);
    CHECK(padding_bounds.width == 40);
    CHECK(padding_bounds.height == 20);
    CHECK(below_bounds.y == 60);
    CHECK(spaced.hit_test({1, 1}) == nullptr);
    CHECK(padded.hit_test({1, 31}) != nullptr);

    space.set(aqr::insets{});
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    aqr::canvas second(atlas, 1);
    aqr::paint_window(shown, {200, 100}, second);
    CHECK(margin_bounds.x == 0);
    CHECK(margin_bounds.y == 0);
    CHECK(padding_bounds.y == 22);
    CHECK(below_bounds.y == 50);

    const auto save =
        aqr::button("Save")
            .padding(aqr::insets{2, 2, 2, 2})
            .margin(aqr::insets{.bottom = 4})
            .on_click([] {});
    static_assert(std::same_as<std::remove_cv_t<decltype(save)>, aqr::text_button>);
    static_assert(has_box_methods<aqr::text_button> && has_box_methods<aqr::row>);
    static_assert(!has_box_methods<aqr::layer> && !has_box_methods<aqr::element>);
    static_assert(std::derived_from<aqr::when, aqr::element> && !std::derived_from<aqr::when, aqr::widget>);

    aqr::rect child_bounds;
    const auto row =
        aqr::row(aqr::draw(aqr::size{10, 10}, [&](aqr::canvas&, aqr::rect bounds, const aqr::theme&) { child_bounds = bounds; }))
            .padding(aqr::insets{3, 5, 0, 0});
    row.measure(1);
    row.arrange({0, 0, 13, 15});
    aqr::canvas third(atlas, 1);
    row.paint(third);
    CHECK(child_bounds.x == 3);
    CHECK(child_bounds.y == 5);
}

TEST_CASE("widgets.layer_list_insert") {
    using namespace std::chrono_literals;
    aqr::glyph_atlas atlas;
    const aqr::list_model<int> items(std::vector{1});
    std::vector<aqr::animated<float>> layers;
    aqr::rect last_bounds;
    const aqr::window shown = aqr::window(
                                  aqr::each(items, [&](aqr::signal<int>) -> aqr::element {
                                      const aqr::animated<float> visible = 0.f;
                                      visible.animate_to(1, aqr::tween{.duration = 100ms, .curve = aqr::linear});
                                      layers.push_back(visible);
                                      return aqr::layer(aqr::draw(aqr::size{40, 20}, [&](aqr::canvas&, aqr::rect bounds, const aqr::theme&) {
                                                 last_bounds = bounds;
                                             }))
                                          .opacity(visible)
                                          .height_factor(visible);
                                  })
    ).padding(aqr::insets{});

    const auto t0 = std::chrono::steady_clock::time_point{} + 2h;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, {200, 100}, first);
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 100ms);

    items.push_back(2);
    aqr::flush_updates();
    CHECK(layers.size() == 2);
    aqr::advance_animations(t0 + 200ms);
    aqr::advance_animations(t0 + 250ms);
    aqr::flush_updates();
    CHECK(layers[1]() == 0.5f);
    aqr::canvas halfway(atlas, 1);
    aqr::paint_window(shown, {200, 100}, halfway);
    CHECK(shown.content().measure(1).height == 30);

    aqr::advance_animations(t0 + 300ms);
    aqr::flush_updates();
    CHECK(!aqr::animations_running());
    CHECK(shown.content().measure(1).height == 40);
}

TEST_CASE("widgets.animation_stops_with_widget") {
    using namespace std::chrono_literals;
    aqr::glyph_atlas atlas;
    const aqr::list_model<int> items(std::vector{1});
    const aqr::window shown = aqr::window(aqr::each(items, [](aqr::signal<int>) -> aqr::element {
        const aqr::animated<float> visible = 0.f;
        visible.animate_to(1, aqr::tween{.duration = 100ms, .curve = aqr::linear});
        const auto content = aqr::draw(aqr::size{40, 20}, [visible](aqr::canvas&, aqr::rect, const aqr::theme&) { visible(); });
        return aqr::layer(content).opacity(visible).with_effect([visible] { visible(); });
    }));
    const auto t0 = std::chrono::steady_clock::time_point{} + 3h;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, {200, 100}, first);
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 50ms);
    aqr::flush_updates();
    aqr::canvas halfway(atlas, 1);
    aqr::paint_window(shown, {200, 100}, halfway);
    CHECK(aqr::animations_running());

    items.erase(0);
    aqr::flush_updates();
    aqr::canvas after(atlas, 1);
    aqr::paint_window(shown, {200, 100}, after);
    CHECK(!aqr::animations_running());
}

TEST_CASE("widgets.with_effect_lifetime") {
    aqr::signal count = 0;
    std::vector<int> seen;
    const aqr::label text =
        aqr::label("Hi")
            .with_effect([&, count] { seen.push_back(count()); });
    static_assert(std::same_as<std::remove_const_t<decltype(text)>, aqr::label>);
    CHECK(seen.empty());

    const aqr::signal theme = aqr::default_theme();
    aqr::detail::element_access::mount(text, theme);
    CHECK(seen == std::vector{0});
    count += 1;
    aqr::flush_updates();
    CHECK(seen == std::vector{0, 1});

    aqr::detail::element_access::mount(text, theme);
    CHECK(seen.size() == 2);

    int added = 0;
    text.with_effect([&] { ++added; });
    CHECK(added == 1);

    aqr::detail::element_access::unmount(text);
    count += 1;
    aqr::flush_updates();
    CHECK(seen.size() == 2);

    aqr::detail::element_access::mount(text, theme);
    CHECK(seen == std::vector{0, 1, 2});
    CHECK(added == 2);
}

TEST_CASE("widgets.with_effect_unmounts_during_start") {
    const aqr::signal source = 0;
    const aqr::signal theme = aqr::default_theme();
    const auto view = aqr::label("Hi");
    int started = 0;
    int later = 0;
    view.with_effect([&] {
            source();

            if (++started == 1) {
                aqr::detail::element_access::unmount(view);
            }
        })
        .with_effect([&] { ++later; });

    aqr::detail::element_access::mount(view, theme);
    CHECK(started == 1);
    CHECK(later == 0);
    source.set(1);
    aqr::flush_updates();
    CHECK(started == 1);

    aqr::detail::element_access::mount(view, theme);
    CHECK(started == 2);
    CHECK(later == 1);
    aqr::detail::element_access::unmount(view);
}

TEST_CASE("widgets.container_mixed_children") {
    const std::vector<aqr::element> middle{aqr::label("b"), aqr::label("c")};
    const std::vector<aqr::label> labels{aqr::label("e")};
    const aqr::column mixed(aqr::label("a"), middle, aqr::label("d"), labels);
    CHECK(mixed.describe() == R"(column(0)[label("a"), label("b"), label("c"), label("d"), label("e")])");

    const auto numbered = std::views::iota(1, 3) | std::views::transform([](int i) { return aqr::label(std::to_string(i)); });
    const aqr::row from_range = aqr::row(numbered, aqr::label("end"));
    CHECK(from_range.describe() == R"(row(0)[label("1"), label("2"), label("end")])");

    CHECK(aqr::row().children(middle, aqr::label("x")).describe() == R"(row(0)[label("b"), label("c"), label("x")])");
    CHECK(aqr::row({aqr::label("y")}).describe() == R"(row(0)[label("y")])");
    CHECK(mixed.children().describe() == "column(0)[]");

    aqr::column original(aqr::label("z"));
    aqr::column copied(original);
    CHECK(copied.describe() == R"(column(0)[label("z")])");
}

TEST_CASE("widgets.with_timer_follows_mount") {
    aqr::signal shown = true;
    aqr::signal ticks = 0;
    const auto clock =
        aqr::label([ticks] { return std::format("{}", ticks()); })
            .with_timer(std::chrono::seconds(1), [ticks] { ticks += 1; });
    CHECK(!aqr::detail::next_timer_deadline());
    const aqr::window window = aqr::window(aqr::column(aqr::when(shown, [clock] { return clock; })));
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(window, window.size(), frame);
    const auto deadline = aqr::detail::next_timer_deadline();
    CHECK(deadline.has_value());

    if (!deadline) {
        return;
    }

    aqr::detail::run_timers(*deadline);
    aqr::flush_updates();
    CHECK(ticks() == 1);
    CHECK(clock.describe() == "label(\"1\")");

    shown.set(false);
    aqr::flush_updates();
    CHECK(!aqr::detail::next_timer_deadline());
    shown.set(true);
    aqr::flush_updates();
    CHECK(aqr::detail::next_timer_deadline().has_value());
    shown.set(false);
    aqr::flush_updates();
}

TEST_CASE("widgets.with_task_follows_mount") {
    aqr::signal shown = true;
    aqr::signal status = std::string("waiting");
    std::atomic<int> starts = 0;
    std::atomic<int> stops = 0;
    const auto writer = aqr::ui_scheduler().writer(status);
    const auto view =
        aqr::label([status] { return status(); })
            .with_task([&, writer](std::stop_token stop) {
                ++starts;
                writer.set("done");
                while (aqr::sleep_for(std::chrono::seconds(10), stop)) {
                }
                ++stops;
            });
    CHECK(starts == 0);
    const aqr::window window = aqr::window(aqr::column(aqr::when(shown, [view] { return view; })));
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(window, window.size(), frame);

    shown.set(false);
    aqr::flush_updates();
    CHECK(starts == 1);
    CHECK(stops == 1);
    aqr::detail::run_posted();
    aqr::flush_updates();
    CHECK(status() == "done");

    shown.set(true);
    aqr::flush_updates();
    shown.set(false);
    aqr::flush_updates();
    CHECK(starts == 2);
    CHECK(stops == 2);
    aqr::detail::run_posted();
}

TEST_CASE("widgets.with_timer_adds_attachments") {
    using namespace std::chrono_literals;
    int first_ticks = 0;
    int second_ticks = 0;
    const auto view =
        aqr::when(true, [] { return aqr::label("Timer"); })
            .with_timer(1s, [&] { ++first_ticks; });
    const aqr::signal theme = aqr::default_theme();
    CHECK(!aqr::detail::next_timer_deadline());

    aqr::detail::element_access::mount(view, theme);
    view.with_timer(2s, [&] { ++second_ticks; });
    aqr::detail::element_access::mount(view, theme);
    const auto deadline = aqr::detail::next_timer_deadline();
    REQUIRE(deadline.has_value());
    CHECK(first_ticks == 0);
    CHECK(second_ticks == 0);
    aqr::detail::run_timers(std::chrono::steady_clock::now() + 2s);
    CHECK(first_ticks == 1);
    CHECK(second_ticks == 1);

    aqr::detail::element_access::unmount(view);
    CHECK(!aqr::detail::next_timer_deadline());
    aqr::detail::element_access::mount(view, theme);
    const auto restarted = aqr::detail::next_timer_deadline();
    REQUIRE(restarted.has_value());
    aqr::detail::run_timers(std::chrono::steady_clock::now() + 2s);
    CHECK(first_ticks == 2);
    CHECK(second_ticks == 2);
    aqr::detail::element_access::unmount(view);
    CHECK(!aqr::detail::next_timer_deadline());
}

TEST_CASE("widgets.with_task_adds_attachments") {
    using namespace std::chrono_literals;
    std::atomic<int> first_starts = 0;
    std::atomic<int> first_stops = 0;
    std::atomic<int> second_starts = 0;
    std::atomic<int> second_stops = 0;
    const aqr::element view = aqr::label("Task");
    view.with_task([&](std::stop_token stop) {
        ++first_starts;
        while (aqr::sleep_for(10s, stop)) {
        }
        ++first_stops;
    });
    const aqr::signal theme = aqr::default_theme();
    CHECK(first_starts == 0);

    aqr::detail::element_access::mount(view, theme);
    view.with_task([&](std::stop_token stop) {
        ++second_starts;
        while (aqr::sleep_for(10s, stop)) {
        }
        ++second_stops;
    });
    aqr::detail::element_access::mount(view, theme);
    aqr::detail::element_access::unmount(view);
    CHECK(first_starts == 1);
    CHECK(first_stops == 1);
    CHECK(second_starts == 1);
    CHECK(second_stops == 1);

    aqr::detail::element_access::mount(view, theme);
    aqr::detail::element_access::unmount(view);
    CHECK(first_starts == 2);
    CHECK(first_stops == 2);
    CHECK(second_starts == 2);
    CHECK(second_stops == 2);
}

TEST_CASE("widgets.empty_lifetime_attachments") {
    using namespace std::chrono_literals;
    std::atomic<int> calls = 0;
    const auto view =
        aqr::element{}
            .with_effect([&] { ++calls; })
            .with_timer(1s, [&] { ++calls; })
            .with_task([&](std::stop_token) { ++calls; });
    aqr::detail::element_access::mount(view, aqr::default_theme());
    aqr::detail::element_access::unmount(view);
    CHECK(calls == 0);
    CHECK(!aqr::detail::next_timer_deadline());
    CHECK_ABORTS(view.with_timer(0s, [] {}));
    CHECK_ABORTS(view.with_timer(-1s, [] {}));
}

std::shared_ptr<aqr::detail::node> tooltip_owner(const aqr::detail::mouse_dispatcher& input) {
    const auto request = input.tooltip();
    return request ? request->owner : nullptr;
}

TEST_CASE("widgets.tooltip_hover") {
    aqr::label caption = aqr::label("Save");
    aqr::row saving = aqr::row(caption).tooltip("Save the file");
    aqr::button plain = aqr::button("Plain");
    aqr::element root = aqr::column(saving, plain).alignment(aqr::main_alignment::start);
    root.measure(1);
    root.arrange({0, 0, 200, 200});
    const auto saving_node = aqr::detail::element_access::node_of(saving);
    const auto inside = aqr::point{saving_node->bounds().x + 2, saving_node->bounds().y + 2};
    const auto plain_bounds = aqr::detail::element_access::node_of(plain)->bounds();
    const auto delay = aqr::default_theme().tooltip_delay;

    aqr::detail::mouse_dispatcher input;
    const auto start = aqr::detail::timer_clock::now();
    mouse(input, root, aqr::mouse_event_type::move, inside);
    CHECK(!input.tooltip());
    aqr::detail::run_timers(start + delay / 2);
    CHECK(!input.tooltip());
    aqr::detail::run_timers(start + delay + std::chrono::milliseconds(50));
    CHECK(tooltip_owner(input) == saving_node);

    const aqr::point moved{inside.x + 1, inside.y + 1};
    mouse(input, root, aqr::mouse_event_type::move, moved);
    click_at(input, root, moved);
    CHECK(tooltip_owner(input) == saving_node);

    if (const auto request = input.tooltip()) {
        CHECK(request->position.x == moved.x);
        CHECK(request->position.y == moved.y);
    }

    mouse(input, root, aqr::mouse_event_type::move, {plain_bounds.x + 2, plain_bounds.y + 2});
    CHECK(!input.tooltip());
    mouse(input, root, aqr::mouse_event_type::move, inside);
    mouse(input, root, aqr::mouse_event_type::leave, inside);
    aqr::detail::run_timers(start + delay * 3);
    CHECK(!input.tooltip());
}

TEST_CASE("widgets.tooltip_waits_for_rest") {
    aqr::button target = aqr::button("Go").tooltip("Goes");
    aqr::element root = aqr::column(target).alignment(aqr::main_alignment::start);
    root.measure(1);
    root.arrange({0, 0, 200, 200});
    const auto delay = aqr::default_theme().tooltip_delay;
    aqr::detail::mouse_dispatcher input;
    const auto start = aqr::detail::timer_clock::now();
    mouse(input, root, aqr::mouse_event_type::move, {2, 2});
    const auto later = aqr::after(delay / 2, [&] { mouse(input, root, aqr::mouse_event_type::move, {3, 3}); });
    aqr::detail::run_timers(start + delay / 2 + std::chrono::milliseconds(5));
    aqr::detail::run_timers(start + delay + std::chrono::milliseconds(10));
    CHECK(!input.tooltip());
    aqr::detail::run_timers(start + delay / 2 + delay + std::chrono::milliseconds(10));
    CHECK(input.tooltip().has_value());
}

TEST_CASE("widgets.tooltip_innermost_owner") {
    aqr::button inner = aqr::button("Inner").tooltip("Inner tip");
    aqr::row outer = aqr::row(inner, aqr::label("Outer")).tooltip("Outer tip");
    aqr::element root = aqr::column(outer).alignment(aqr::main_alignment::start);
    root.measure(1);
    root.arrange({0, 0, 300, 200});
    const auto inner_bounds = aqr::detail::element_access::node_of(inner)->bounds();
    aqr::detail::mouse_dispatcher input;
    mouse(input, root, aqr::mouse_event_type::move, {inner_bounds.x + 2, inner_bounds.y + 2});
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + aqr::default_theme().tooltip_delay * 2);
    CHECK(tooltip_owner(input) == aqr::detail::element_access::node_of(inner));
}

TEST_CASE("widgets.tooltip_enabled") {
    aqr::signal enabled = false;
    aqr::button inner = aqr::button("Inner").tooltip("Inner tip", [enabled] { return enabled(); });
    aqr::row outer = aqr::row(inner, aqr::label("Outer")).tooltip("Outer tip");
    aqr::button off = aqr::button("Off").tooltip(aqr::label("Off tip"), false);
    aqr::element root = aqr::column(outer, off).alignment(aqr::main_alignment::start);
    root.measure(1);
    root.arrange({0, 0, 300, 200});
    const auto inner_node = aqr::detail::element_access::node_of(inner);
    const auto outer_node = aqr::detail::element_access::node_of(outer);
    const auto off_bounds = aqr::detail::element_access::node_of(off)->bounds();
    const auto delay = aqr::default_theme().tooltip_delay;
    aqr::detail::mouse_dispatcher input;

    mouse(input, root, aqr::mouse_event_type::move, {inner_node->bounds().x + 2, inner_node->bounds().y + 2});
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + delay * 2);
    CHECK(tooltip_owner(input) == outer_node);

    enabled.set(true);
    aqr::flush_updates();
    input.refresh(root);
    CHECK(!input.tooltip());
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + delay * 2);
    CHECK(tooltip_owner(input) == inner_node);

    enabled.set(false);
    aqr::flush_updates();
    input.refresh(root);
    CHECK(!input.tooltip());
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + delay * 2);
    CHECK(tooltip_owner(input) == outer_node);

    mouse(input, root, aqr::mouse_event_type::move, {off_bounds.x + 2, off_bounds.y + 2});
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + delay * 2);
    CHECK(!input.tooltip());
}

TEST_CASE("widgets.tooltip_unmount") {
    aqr::signal shown = true;
    aqr::button target = aqr::button("Go").tooltip("Goes");
    aqr::element root = aqr::column(aqr::when([shown] { return shown(); }, [target] { return target; }))
                            .alignment(aqr::main_alignment::start);
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    root.measure(1);
    root.arrange({0, 0, 200, 200});
    aqr::detail::mouse_dispatcher input;
    mouse(input, root, aqr::mouse_event_type::move, {2, 2});
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + aqr::default_theme().tooltip_delay * 2);
    CHECK(input.tooltip().has_value());
    shown.set(false);
    aqr::flush_updates();
    CHECK(!input.tooltip());
    input.refresh(root);
    CHECK(!input.tooltip());
}

TEST_CASE("widgets.tooltip_content") {
    aqr::signal text = std::string("Save the file");
    aqr::button saving = aqr::button("Save").tooltip(text);
    auto& source = *aqr::detail::element_access::node_of(saving)->tooltip();
    const auto content = aqr::detail::tooltip_content(source);
    CHECK(content.describe() == R"(tooltip[label("Save the file")])");
    CHECK(aqr::detail::element_access::node_of(aqr::detail::tooltip_content(source)) == aqr::detail::element_access::node_of(content));

    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    const auto text_size = aqr::label("Save the file").measure(1);
    const auto size = content.measure(1);
    const aqr::detail::tooltip_style style;
    CHECK(size.width == text_size.width + style.padding.start + style.padding.end);
    CHECK(size.height == text_size.height + style.padding.top + style.padding.bottom);

    text.set("Save");
    aqr::flush_updates();
    CHECK(content.describe() == R"(tooltip[label("Save")])");
    CHECK(aqr::detail::element_access::updates(content)->needs_layout);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    content.arrange({0, 0, size.width, size.height});
    content.paint(frame);
    CHECK(frame.instances().size() >= 3);

    if (!frame.instances().empty()) {
        CHECK(frame.instances().front().color[3] == 1);
    }

    aqr::label custom = aqr::label("Custom");
    aqr::button with_custom = aqr::button("Go").tooltip(custom);
    const auto custom_content = aqr::detail::tooltip_content(*aqr::detail::element_access::node_of(with_custom)->tooltip());
    CHECK(custom_content.describe() == R"(tooltip[label("Custom")])");
    CHECK(custom_content.measure(1).width == custom.measure(1).width);
}

std::vector<std::shared_ptr<aqr::detail::node>> owners(const std::vector<aqr::detail::open_popup>& popups) {
    return popups | std::views::transform(&aqr::detail::open_popup::owner) | std::ranges::to<std::vector>();
}

TEST_CASE("widgets.popup_anchors") {
    aqr::signal open = false;
    aqr::signal other_open = true;
    aqr::signal visible = true;
    aqr::button opener = aqr::button("Open").popup(open, aqr::label("Menu"));
    aqr::button other = aqr::button("Other").popup(other_open, aqr::label("More"), aqr::popup_side::end);
    const auto root = aqr::column(opener, aqr::when(visible, [&] { return aqr::element(other); }));
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();

    const auto opener_node = aqr::detail::element_access::node_of(opener);
    const auto other_node = aqr::detail::element_access::node_of(other);
    CHECK(owners(aqr::detail::open_popups(root)) == std::vector{other_node});
    CHECK(other_node->popup()->side == aqr::popup_side::end);

    open.set(true);
    aqr::flush_updates();
    CHECK((owners(aqr::detail::open_popups(root)) == std::vector{opener_node, other_node}));

    visible.set(false);
    aqr::flush_updates();
    CHECK(owners(aqr::detail::open_popups(root)) == std::vector{opener_node});
    visible.set(true);
    aqr::flush_updates();
    CHECK(aqr::detail::open_popups(root).size() == 2);

    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(aqr::detail::open_popups(root).size() == 2);

    aqr::signal late_open = true;
    aqr::button late = aqr::button("Late");
    const auto late_root = aqr::column(late);
    aqr::detail::element_access::mount(late_root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(aqr::detail::open_popups(late_root).empty());
    late.popup(late_open, aqr::label("Late menu"));
    CHECK(aqr::detail::open_popups(late_root).size() == 1);
}

TEST_CASE("widgets.popup_content") {
    aqr::signal open = true;
    aqr::label menu = aqr::label("Menu");
    aqr::button opener = aqr::button("Open").popup(open, menu);
    auto& source = *aqr::detail::element_access::node_of(opener)->popup();
    const auto content = aqr::detail::popup_content(source);
    CHECK(content.describe() == R"(popup[label("Menu")])");
    CHECK(aqr::detail::element_access::node_of(aqr::detail::popup_content(source)) == aqr::detail::element_access::node_of(content));
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(content.measure(1).width == menu.measure(1).width);

    int clicks = 0;
    const auto choice = aqr::button("Choose").on_click([&] { ++clicks; });
    const auto padded = aqr::column(choice).padding(aqr::insets::uniform(6));
    aqr::button with_button = aqr::button("Open").popup(open, padded);
    const auto framed = aqr::detail::popup_content(*aqr::detail::element_access::node_of(with_button)->popup());
    aqr::detail::element_access::mount(framed, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    const auto size = framed.measure(1);
    framed.arrange({0, 0, size.width, size.height});
    const auto bounds = aqr::detail::element_access::node_of(choice)->bounds();
    const aqr::point middle{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    CHECK(framed.hit_test(middle) == aqr::detail::element_access::node_of(choice));
    CHECK(framed.hit_test({1, 1}) == aqr::detail::element_access::node_of(padded));
    aqr::detail::mouse_dispatcher mouse;
    mouse.dispatch(framed, {.type = aqr::mouse_event_type::press, .position = middle, .button = aqr::mouse_button::left});
    mouse.dispatch(framed, {.type = aqr::mouse_event_type::release, .position = middle, .button = aqr::mouse_button::left});
    CHECK(clicks == 1);
}

TEST_CASE("widgets.focus_first") {
    aqr::button first = aqr::button("First");
    aqr::button second = aqr::button("Second");
    const auto root = aqr::column(aqr::label("Title"), first, second);
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    const auto updates = aqr::detail::element_access::updates(root);
    CHECK(aqr::detail::focus_first(root));
    CHECK(updates->focused.lock() == aqr::detail::element_access::node_of(first));
    CHECK(!updates->focus_visible);
    aqr::detail::set_focus(*updates, aqr::detail::element_access::node_of(second));
    CHECK(!aqr::detail::focus_first(root));
    CHECK(updates->focused.lock() == aqr::detail::element_access::node_of(second));

    const auto empty = aqr::column(aqr::label("Nothing"));
    aqr::detail::element_access::mount(empty, aqr::signal<aqr::theme>(aqr::default_theme()));
    CHECK(!aqr::detail::focus_first(empty));
}

float switch_thumb_x(const aqr::toggle_switch& control) {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    control.paint(frame);
    CHECK(frame.instances().size() == 2);
    return frame.instances().size() == 2 ? frame.instances()[1].rect[0] : -1;
}

TEST_CASE("widgets.toggle_switch_click") {
    using namespace std::chrono_literals;
    aqr::signal on = false;
    std::vector<bool> changes;
    aqr::toggle_switch control = aqr::toggle_switch(on).text("Wi-Fi").on_change([&](bool next) { changes.push_back(next); });
    CHECK(control.describe() == R"(toggle_switch(false, "Wi-Fi"))");
    control.arrange({10, 20, 36, 20});
    CHECK(switch_thumb_x(control) == 12);

    aqr::detail::mouse_dispatcher input;
    click_at(input, control, {20, 30});
    CHECK(on());
    CHECK(changes == std::vector{true});
    const auto t0 = std::chrono::steady_clock::now();
    aqr::advance_animations(t0);
    CHECK(switch_thumb_x(control) == 12);
    aqr::advance_animations(t0 + 1s);
    CHECK(switch_thumb_x(control) == 28);

    mouse(input, control, aqr::mouse_event_type::press, {20, 30}, aqr::mouse_button::left);
    mouse(input, control, aqr::mouse_event_type::release, {20, 80}, aqr::mouse_button::left);
    CHECK(on());

    on.set(false);
    aqr::flush_updates();
    CHECK(control.describe() == R"(toggle_switch(false, "Wi-Fi"))");
    aqr::advance_animations(t0 + 2s);
    aqr::advance_animations(t0 + 3s);
    CHECK(switch_thumb_x(control) == 12);
    CHECK(changes == std::vector{true});
}

TEST_CASE("widgets.toggle_switch_binding") {
    using namespace std::chrono_literals;
    aqr::signal data = false;
    bool accept = false;
    std::vector<bool> changes;
    aqr::toggle_switch control = aqr::toggle_switch(aqr::binding([data] { return data(); }, [&](bool next) {
                                                                     if (accept){ data.set(next);
} }))
                                     .on_change([&](bool next) { changes.push_back(next); });
    control.arrange({10, 20, 36, 20});

    aqr::detail::mouse_dispatcher input;
    click_at(input, control, {20, 30});
    CHECK(changes.empty());
    CHECK(control.describe() == "toggle_switch(false)");
    const auto t0 = std::chrono::steady_clock::now();
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 1s);
    CHECK(switch_thumb_x(control) == 12);

    accept = true;
    click_at(input, control, {20, 30});
    CHECK(changes == std::vector{true});
    CHECK(control.describe() == "toggle_switch(true)");
    aqr::advance_animations(t0 + 2s);
    aqr::advance_animations(t0 + 3s);
    CHECK(switch_thumb_x(control) == 28);
}

TEST_CASE("widgets.toggle_switch_initial") {
    aqr::toggle_switch control = aqr::toggle_switch(true);
    control.arrange({10, 20, 36, 20});
    CHECK(control.describe() == "toggle_switch(true)");
    CHECK(switch_thumb_x(control) == 28);
    CHECK(control.measure(1).width == 36);
}

TEST_CASE("widgets.toggle_switch_drag") {
    using namespace std::chrono_literals;
    aqr::signal on = false;
    int changes = 0;
    aqr::toggle_switch control = aqr::toggle_switch(on).on_change([&](bool) { ++changes; });
    control.arrange({10, 20, 36, 20});
    aqr::detail::mouse_dispatcher input;

    mouse(input, control, aqr::mouse_event_type::press, {20, 30}, aqr::mouse_button::left);
    mouse(input, control, aqr::mouse_event_type::move, {22, 30});
    CHECK(switch_thumb_x(control) == 12);
    mouse(input, control, aqr::mouse_event_type::release, {22, 30}, aqr::mouse_button::left);
    CHECK(on());
    CHECK(changes == 1);
    const auto t0 = std::chrono::steady_clock::now();
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 1s);

    mouse(input, control, aqr::mouse_event_type::press, {36, 30}, aqr::mouse_button::left);
    mouse(input, control, aqr::mouse_event_type::move, {30, 30});
    CHECK(switch_thumb_x(control) == 22);
    mouse(input, control, aqr::mouse_event_type::move, {100, 30});
    CHECK(switch_thumb_x(control) == 28);
    mouse(input, control, aqr::mouse_event_type::move, {32, 30});
    CHECK(switch_thumb_x(control) == 24);
    mouse(input, control, aqr::mouse_event_type::release, {32, 30}, aqr::mouse_button::left);
    CHECK(on());
    CHECK(changes == 1);
    aqr::advance_animations(t0 + 2s);
    aqr::advance_animations(t0 + 3s);
    CHECK(switch_thumb_x(control) == 28);

    mouse(input, control, aqr::mouse_event_type::press, {36, 30}, aqr::mouse_button::left);
    mouse(input, control, aqr::mouse_event_type::move, {-50, 60});
    CHECK(switch_thumb_x(control) == 12);
    mouse(input, control, aqr::mouse_event_type::release, {27, 60}, aqr::mouse_button::left);
    CHECK(!on());
    CHECK(changes == 2);

    mouse(input, control, aqr::mouse_event_type::press, {20, 30}, aqr::mouse_button::left);
    mouse(input, control, aqr::mouse_event_type::move, {40, 30});
    CHECK(switch_thumb_x(control) == 28);
    mouse(input, control, aqr::mouse_event_type::cancel, {40, 30});
    mouse(input, control, aqr::mouse_event_type::release, {40, 30}, aqr::mouse_button::left);
    aqr::advance_animations(t0 + 4s);
    aqr::advance_animations(t0 + 5s);
    CHECK(switch_thumb_x(control) == 12);
    CHECK(!on());
    CHECK(changes == 2);
}

std::vector<aqr::draw_instance> painted(const aqr::element& target) {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    target.paint(frame);
    return {frame.instances().begin(), frame.instances().end()};
}

bool has_bounds(const aqr::draw_instance& instance, std::array<float, 4> bounds) {
    return instance.rect == bounds;
}

TEST_CASE("widgets.progress_bar") {
    using namespace std::chrono_literals;
    aqr::signal amount = 0.25f;
    aqr::progress_indicator bar = aqr::progress_indicator(amount);
    CHECK(bar.describe() == "progress_indicator(0.25)");
    CHECK(bar.measure(1).width == 200);
    CHECK(bar.measure(1).height == 4);
    bar.arrange({10, 20, 200, 12});
    auto shapes = painted(bar);
    CHECK(shapes.size() == 2);

    if (shapes.size() != 2) {
        return;
    }

    CHECK(has_bounds(shapes[0], {10, 24, 200, 4}));
    CHECK(has_bounds(shapes[1], {10, 24, 50, 4}));

    amount.set(2);
    aqr::flush_updates();
    CHECK(bar.value() == 1);
    CHECK(bar.describe() == "progress_indicator(1)");
    const auto t0 = std::chrono::steady_clock::now();
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 100ms);
    shapes = painted(bar);
    CHECK(shapes.size() == 2);
    CHECK(shapes[1].rect[2] > 50);
    CHECK(shapes[1].rect[2] < 200);
    aqr::advance_animations(t0 + 1s);
    shapes = painted(bar);
    CHECK(shapes.size() == 2);
    CHECK(has_bounds(shapes[1], {10, 24, 200, 4}));

    amount.set(-1);
    aqr::flush_updates();
    aqr::advance_animations(t0 + 2s);
    aqr::advance_animations(t0 + 3s);
    CHECK(painted(bar).size() == 1);
    CHECK(!aqr::animations_running());

    CHECK_ABORTS({ amount.set(std::numeric_limits<float>::quiet_NaN());
        aqr::flush_updates(); });
}

TEST_CASE("widgets.progress_dynamic_shape") {
    aqr::signal shape = aqr::progress_shape::bar;
    const auto bar = aqr::progress_indicator(0.5f).shape(shape);
    CHECK(bar.describe() == "progress_indicator(0.5)");
    shape.set(aqr::progress_shape::circle);
    aqr::flush_updates();
    CHECK(bar.describe() == "progress_indicator(0.5, circle)");
    CHECK(bar.shape() == aqr::progress_shape::circle);
}

TEST_CASE("widgets.progress_indeterminate") {
    using namespace std::chrono_literals;
    aqr::signal busy = true;
    aqr::progress_indicator bar = aqr::progress_indicator(0.5f).indeterminate(busy);
    CHECK(bar.describe() == "progress_indicator(indeterminate)");
    CHECK(bar.indeterminate());
    CHECK(aqr::progress_indicator().describe() == "progress_indicator(indeterminate)");
    bar.arrange({0, 0, 100, 4});

    CHECK(painted(bar).size() == 1);
    CHECK(aqr::animations_running());
    const auto t0 = std::chrono::steady_clock::now();
    aqr::advance_animations(t0);
    CHECK(painted(bar).size() == 1);
    aqr::advance_animations(t0 + 750ms);
    auto shapes = painted(bar);
    CHECK(shapes.size() == 2);
    CHECK(has_bounds(shapes[1], {30, 0, 40, 4}));

    CHECK(aqr::advance_animations(t0 + 800ms));
    CHECK(!aqr::advance_animations(t0 + 816ms));
    painted(bar);
    CHECK(aqr::animations_running());

    busy.set(false);
    aqr::flush_updates();
    CHECK(bar.describe() == "progress_indicator(0.5)");
    CHECK(!aqr::advance_animations(t0 + 832ms));
    shapes = painted(bar);
    CHECK(shapes.size() == 2);
    CHECK(has_bounds(shapes[1], {0, 0, 50, 4}));
    CHECK(!aqr::animations_running());
}

TEST_CASE("widgets.progress_reduced_motion") {
    aqr::detail::apply_settings({.reduced_motion = true});
    aqr::flush_updates();
    aqr::progress_indicator bar = aqr::progress_indicator();
    bar.arrange({0, 0, 100, 4});
    auto shapes = painted(bar);
    CHECK(shapes.size() == 2);
    CHECK(has_bounds(shapes[1], {30, 0, 40, 4}));
    aqr::progress_indicator circle = aqr::progress_indicator().shape(aqr::progress_shape::circle);
    circle.arrange({0, 0, 24, 24});
    shapes = painted(circle);
    constexpr float pi = std::numbers::pi_v<float>;
    CHECK(shapes.size() == 2);
    CHECK(shapes[1].data == std::array{12.0f, 12.0f, 0.0f, pi / 4});
    CHECK(!aqr::animations_running());
    aqr::detail::apply_settings({});
    aqr::flush_updates();
}

TEST_CASE("widgets.progress_circle") {
    aqr::progress_indicator circle = aqr::progress_indicator(0.25f).shape(aqr::progress_shape::circle);
    CHECK(circle.describe() == "progress_indicator(0.25, circle)");
    CHECK(circle.shape() == aqr::progress_shape::circle);
    CHECK(circle.measure(1).width == 24);
    CHECK(circle.measure(1).height == 24);
    circle.arrange({0, 0, 40, 24});
    const auto shapes = painted(circle);
    constexpr float pi = std::numbers::pi_v<float>;
    CHECK(shapes.size() == 2);

    if (shapes.size() != 2) {
        return;
    }

    CHECK(shapes[0].shape[2] == aqr::detail::kind_arc);
    CHECK(shapes[0].shape[3] == 10);
    CHECK(shapes[0].data == std::array{20.0f, 12.0f, pi, pi});
    CHECK(shapes[1].data == std::array{20.0f, 12.0f, pi / 4, pi / 4});

    using namespace std::chrono_literals;
    aqr::progress_indicator spinner = aqr::progress_indicator().shape(aqr::progress_shape::circle);
    spinner.arrange({0, 0, 24, 24});
    painted(spinner);
    const auto t0 = std::chrono::steady_clock::now();
    aqr::advance_animations(t0);
    const auto first = painted(spinner);
    aqr::advance_animations(t0 + 300ms);
    const auto later = painted(spinner);
    CHECK(first.size() == 2);
    CHECK(later.size() == 2);
    CHECK(first[1].data[2] < later[1].data[2]);
    aqr::advance_animations(t0 + 316ms);
    aqr::advance_animations(t0 + 332ms);
    CHECK(!aqr::animations_running());
}
