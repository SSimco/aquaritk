#include <catch2/catch_test_macros.hpp>

import aqr;
import std;
import aqr.widgets;
import aqr.controls;
#include "widgets_helpers.hpp"

namespace {

std::shared_ptr<aqr::detail::node> dock_find(const std::shared_ptr<aqr::detail::node>& from, std::string_view prefix) {
    if (!from) {
        return nullptr;
    }

    if (from->describe().starts_with(prefix)) {
        return from;
    }

    std::shared_ptr<aqr::detail::node> found;
    from->for_each_child([&](const aqr::element& child) {
        if (!found) {
            found = dock_find(node_of(child), prefix);
        }
    });
    return found;
}

aqr::rect dock_box(const aqr::element& root, std::string_view prefix) {
    const auto found = dock_find(node_of(root), prefix);
    REQUIRE(found != nullptr);
    return found->to_window(found->bounds());
}

std::vector<std::string> group_panels(const aqr::dock_layout& layout, aqr::dock_edge edge, std::size_t group) {
    const auto& groups = layout.area(edge).groups;
    return group < groups.size() ? groups[group].panels : std::vector<std::string>{};
}

struct dock_fixture {
    std::vector<aqr::native_drag> started;
    bool carries = true;
    std::shared_ptr<aqr::detail::window_services> services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .start_drag = [this](aqr::native_drag drag) {
            started.push_back(std::move(drag));
            return true; },
        .carries_windows = [this] { return carries; },
    });
    aqr::detail::input_window_scope scope{services};
    aqr::signal<aqr::dock_layout> layout;
    aqr::element dock;
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;
    aqr::detail::drop_dispatcher drops;
    std::vector<std::string> types{"application/x-aqr-dock-panel"};

    static aqr::dock_panel panel(std::string id, bool closable = false) {
        const std::string title(1, static_cast<char>(std::toupper(static_cast<unsigned char>(id.front()))));
        return aqr::dock_panel(id, title, [title](bool floating) { return aqr::element(aqr::label(std::format("{} page{}", title, floating ? " in a window" : ""))); }).size({200, 150}).closable(closable);
    }

    explicit dock_fixture(aqr::dock_layout initial, bool closable = false)
        : layout(std::move(initial)),
          dock(aqr::dock(aqr::label("Center"), {panel("a", closable), panel("b", closable), panel("c", closable)}).layout(layout)),
          shown(aqr::window(dock).padding(aqr::insets{})) {
        paint();
    }

    void paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {800, 500}, frame);
    }

    void drag_tab(std::string_view title) {
        const auto box = dock_box(shown.content(), std::format(R"(label("{}")", title));
        const aqr::point from{box.x + box.width / 2, box.y + box.height / 2};
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::press, .position = from, .button = aqr::mouse_button::left});
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::move, .position = {from.x + 30, from.y + 30}});
        aqr::flush_updates();
        paint();
    }

    std::optional<aqr::drop_answer> drop(aqr::drop_phase phase, aqr::point at) {
        auto answer = drops.dispatch(shown.content(), {.phase = phase, .position = at, .mime_types = types, .actions = aqr::drop_action::move, .action = aqr::drop_action::move});
        aqr::flush_updates();
        paint();
        return answer;
    }

    void finish(aqr::drag_result result) {
        started.back().on_finished(result);
        aqr::flush_updates();
        paint();
    }

    std::vector<std::shared_ptr<aqr::detail::window_request>> windows() const { return aqr::detail::open_windows(shown.content()); }
};

aqr::dock_layout start_and_end() {
    aqr::dock_layout layout;
    layout.start.groups = {{.panels = {"a"}}, {.panels = {"b"}}};
    layout.end.groups = {{.panels = {"c"}}};
    return layout;
}

}

TEST_CASE("dock.layout_text") {
    aqr::dock_layout layout;
    layout.start = {.groups = {{.panels = {"a", "b"}, .selected = 1, .size = 120}, {.panels = {"c"}}}, .size = 240};
    layout.bottom.groups = {{.panels = {"d"}}};
    layout.floating = {"e"};
    const auto text = aqr::format_dock_layout(layout);
    CHECK(text == "start 240\n  group 120 1 a b\n  group 0 0 c\nend 0\nbottom 0\n  group 0 0 d\nfloating e\n");
    CHECK(aqr::parse_dock_layout(text) == layout);
    CHECK(aqr::parse_dock_layout("") == aqr::dock_layout{});
    CHECK(!aqr::parse_dock_layout("group 0 0 a\n"));
    CHECK(!aqr::parse_dock_layout("start wide\n"));
    CHECK(!aqr::parse_dock_layout("start 10\n  group 0 0\n"));
    CHECK(!aqr::parse_dock_layout("top 10\n"));
    CHECK(!aqr::parse_dock_layout("start -1\n"));
}

TEST_CASE("dock.structure", "[display]") {
    auto layout = start_and_end();
    layout.start.groups[1].panels.push_back("unknown");
    dock_fixture app{layout};
    const auto shown = app.shown.content().describe();
    CAPTURE(shown);
    CHECK(shown.contains(R"(label("A page"))"));
    CHECK(shown.contains(R"(label("B page"))"));
    CHECK(shown.contains(R"(label("C page"))"));
    CHECK(shown.contains(R"(label("Center"))"));
    CHECK(app.windows().empty());

    const auto a = dock_box(app.shown.content(), R"(label("A page"))");
    const auto b = dock_box(app.shown.content(), R"(label("B page"))");
    const auto c = dock_box(app.shown.content(), R"(label("C page"))");
    const auto center = dock_box(app.shown.content(), R"(label("Center"))");
    CHECK(a.x < center.x);
    CHECK(a.y < b.y);
    CHECK(c.x > center.x);

    aqr::dock_layout tabbed;
    tabbed.start.groups = {{.panels = {"a", "b"}}};
    dock_fixture tabs{tabbed};
    const auto tab = dock_box(tabs.shown.content(), R"(label("B")");
    click_at(tabs.mouse, tabs.shown.content(), {tab.x + tab.width / 2, tab.y + tab.height / 2});
    aqr::flush_updates();
    CHECK(aqr::untracked(tabs.layout).start.groups[0].selected == 1);

    const auto plain = aqr::dock(aqr::label("Center"), {dock_fixture::panel("a"), dock_fixture::panel("b")});
    aqr::window window = aqr::window(plain).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(window, {800, 500}, frame);
    CHECK(window.content().describe().contains(R"(label("B page"))"));
}

TEST_CASE("dock.drop_places", "[display]") {
    dock_fixture app{start_and_end()};
    const auto before = aqr::untracked(app.layout);

    app.drag_tab("C");
    REQUIRE(app.started.size() == 1);
    CHECK(app.started[0].formats[0].mime_type == "application/x-aqr-dock-panel");
    CHECK(aqr::untracked(app.layout).end.groups.empty());
    CHECK(aqr::untracked(app.layout).floating == std::vector<std::string>{"c"});
    REQUIRE(app.windows().size() == 1);
    CHECK(app.windows()[0]->follow_drag);

    const auto a = dock_box(app.shown.content(), R"(label("A page"))");
    const aqr::point middle{a.x + a.width / 2, a.y + a.height / 2};
    CHECK(app.drop(aqr::drop_phase::enter, middle).has_value());
    CHECK(app.windows().size() == 1);
    CHECK(group_panels(aqr::untracked(app.layout), aqr::dock_edge::start, 0) == std::vector<std::string>{"a"});

    const auto center = dock_box(app.shown.content(), R"(label("Center"))");
    CHECK(!app.drop(aqr::drop_phase::move, {center.x + center.width / 2, center.y + center.height / 2}).has_value());
    CHECK(app.windows().size() == 1);

    const auto first = dock_box(app.shown.content(), R"(label("A page"))");
    const aqr::point start{first.x + first.width / 2, first.y + 4};
    CHECK(app.drop(aqr::drop_phase::move, start).has_value());
    const auto moved = dock_box(app.shown.content(), R"(label("A page"))");
    CHECK(moved.y > first.y);
    CHECK(app.drop(aqr::drop_phase::move, start).has_value());
    CHECK(app.windows().size() == 1);
    CHECK(app.drop(aqr::drop_phase::drop, start).has_value());
    CHECK(app.windows().empty());
    CHECK(group_panels(aqr::untracked(app.layout), aqr::dock_edge::start, 0) == std::vector<std::string>{"c"});
    CHECK(group_panels(aqr::untracked(app.layout), aqr::dock_edge::start, 1) == std::vector<std::string>{"a"});
    CHECK(aqr::untracked(app.layout).floating.empty());
    app.finish({.action = aqr::drop_action::move, .dropped = true});
    CHECK(aqr::untracked(app.layout).floating.empty());

    app.drag_tab("B");
    CHECK(app.drop(aqr::drop_phase::enter, {790, 250}).has_value());
    CHECK(app.drop(aqr::drop_phase::drop, {790, 250}).has_value());
    app.finish({.action = aqr::drop_action::move, .dropped = true});
    CHECK(group_panels(aqr::untracked(app.layout), aqr::dock_edge::end, 0) == std::vector<std::string>{"b"});

    app.drag_tab("B");
    const auto tab = dock_box(app.shown.content(), R"(label("A")");
    CHECK(app.drop(aqr::drop_phase::enter, {tab.x + 1, tab.y + tab.height / 2}).has_value());
    CHECK(app.drop(aqr::drop_phase::drop, {tab.x + 1, tab.y + tab.height / 2}).has_value());
    app.finish({.action = aqr::drop_action::move, .dropped = true});
    CHECK(group_panels(aqr::untracked(app.layout), aqr::dock_edge::start, 1) == std::vector<std::string>{"b", "a"});
    CHECK(aqr::untracked(app.layout).start.groups[1].selected == 0);
    CHECK(aqr::untracked(app.layout) != before);
}

TEST_CASE("dock.escape_floating_and_closing", "[display]") {
    dock_fixture app{start_and_end()};
    const auto before = aqr::untracked(app.layout);

    app.drag_tab("A");
    const auto b = dock_box(app.shown.content(), R"(label("B page"))");
    CHECK(app.drop(aqr::drop_phase::enter, {b.x + b.width / 2, b.y + b.height / 2}).has_value());
    app.drop(aqr::drop_phase::leave, {0, 0});
    app.finish({.action = aqr::drop_action::none, .dropped = false});
    CHECK(aqr::untracked(app.layout) == before);
    CHECK(app.windows().empty());

    app.drag_tab("A");
    app.finish({.action = aqr::drop_action::none, .dropped = true});
    CHECK(aqr::untracked(app.layout).floating == std::vector<std::string>{"a"});
    REQUIRE(app.windows().size() == 1);

    app.windows()[0]->open.set(false);
    aqr::flush_updates();
    app.paint();
    CHECK(group_panels(aqr::untracked(app.layout), aqr::dock_edge::start, 0) == std::vector<std::string>{"a"});
    CHECK(aqr::untracked(app.layout).floating.empty());
    CHECK(app.windows().empty());
}

TEST_CASE("dock.without_carried_windows", "[display]") {
    dock_fixture app{start_and_end()};
    app.carries = false;

    app.drag_tab("C");
    CHECK(aqr::untracked(app.layout).floating == std::vector<std::string>{"c"});
    CHECK(app.windows().empty());
    app.finish({.action = aqr::drop_action::none, .dropped = true});
    CHECK(app.windows().size() == 1);
}

TEST_CASE("dock.closable", "[display]") {
    dock_fixture app{start_and_end(), true};

    const auto tab = dock_box(app.shown.content(), R"(label("B")");
    const auto page = dock_box(app.shown.content(), R"(label("B page")");
    click_at(app.mouse, app.shown.content(), {page.x + page.width - 14, tab.y + tab.height / 2});
    aqr::flush_updates();
    app.paint();
    CHECK(aqr::untracked(app.layout).start.groups.size() == 1);
    CHECK(group_panels(aqr::untracked(app.layout), aqr::dock_edge::start, 0) == std::vector<std::string>{"a"});
    CHECK(!app.shown.content().describe().contains(R"(label("B page"))"));

    app.drag_tab("A");
    app.finish({.action = aqr::drop_action::none, .dropped = true});
    REQUIRE(app.windows().size() == 1);
    app.windows()[0]->open.set(false);
    aqr::flush_updates();
    app.paint();
    CHECK(aqr::untracked(app.layout).floating.empty());
    CHECK(aqr::untracked(app.layout).start.groups.empty());
    CHECK(app.windows().empty());
}
