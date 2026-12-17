#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;

aqr::scroll_view without_bars(aqr::element content) {
    auto style = aqr::resolve_style(aqr::scroll_view_style{}, aqr::default_theme());
    style.bar_width = 0;
    return aqr::scroll_view(std::move(content)).style(style);
}

struct scroll_probe : aqr::detail::node {
    aqr::size preferred{100, 500};
    aqr::rect placed;
    int measurements = 0;
    int arrangements = 0;
    int presses = 0;
    int releases = 0;
    int enters = 0;
    int leaves = 0;
    int cancellations = 0;
    int unmounts = 0;
    int mounts = 0;

    void inspect(aqr::diagnostics& into) const override { into.kind("scroll_probe"); }

    void mount(const aqr::detail::mount_context& context) override {
        ++mounts;
        node::mount(context);
    }

    aqr::size natural_size(float) override {
        ++measurements;
        return preferred;
    }

    void arrange(aqr::rect bounds) override {
        node::arrange(bounds);
        placed = bounds;
        ++arrangements;
    }

    void paint(aqr::canvas& target) const override { target.fill_rounded_rect(bounds_, 0, aqr::rgb(0x123456)); }

    void unmount() override {
        ++unmounts;
        node::unmount();
    }

    bool on_mouse(const aqr::mouse_event& event) override {
        switch (event.type) {
        case aqr::mouse_event_type::press:
            ++presses;
            return true;
        case aqr::mouse_event_type::release:
            ++releases;
            return true;
        case aqr::mouse_event_type::enter:
            ++enters;
            break;
        case aqr::mouse_event_type::leave:
            ++leaves;
            break;
        case aqr::mouse_event_type::cancel:
            ++cancellations;
            break;
        default:
            break;
        }
        return false;
    }
};

void paint(const aqr::window& window, aqr::glyph_atlas& atlas, aqr::size size, float scale = 1) {
    aqr::canvas frame(atlas, scale);
    aqr::paint_window(window, size, frame);
}

void scroll_click(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::point position) {
    input.dispatch(root, {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::left});
    input.dispatch(root, {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::left});
}

TEST_CASE("scroll.offset_skips_measurement") {
    const auto child = std::make_shared<scroll_probe>();
    const auto sibling = std::make_shared<scroll_probe>();
    sibling->preferred = {40, 20};
    const auto view = without_bars(aqr::column(aqr::element(child))).size(aqr::size{100, 80});
    const auto content = aqr::column(view, aqr::element(sibling));
    const auto window = aqr::window(content).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {200, 200});
    CHECK(child->measurements == 1);
    CHECK(sibling->measurements == 1);

    const auto updates = aqr::detail::element_access::updates(content);
    view.scroll_to(50);
    CHECK(view.offset() == 50);
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_arrange);
    CHECK(updates->needs_paint);
    paint(window, atlas, {200, 200});
    CHECK(child->measurements == 1);
    CHECK(sibling->measurements == 1);
    CHECK(child->placed.y == -50);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_arrange);
    CHECK(!updates->needs_paint);

    const int arranged = child->arrangements;
    view.scroll_to(50);
    paint(window, atlas, {200, 200});
    CHECK(child->arrangements == arranged);

    view.scroll_to(10000);
    paint(window, atlas, {200, 200});
    CHECK(view.offset() == 420);
    CHECK(child->placed.y == -420);
    CHECK(child->measurements == 1);
    CHECK(sibling->measurements == 1);

    view.scroll_to(-20);
    paint(window, atlas, {200, 200});
    CHECK(view.offset() == 0);
    CHECK(child->placed.y == 0);
    CHECK(child->measurements == 1);
    CHECK(sibling->measurements == 1);
}

TEST_CASE("scroll.content_and_viewport_changes") {
    const auto child = std::make_shared<scroll_probe>();
    const auto view = without_bars(aqr::element(child)).scroll_to(1000);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 100});
    CHECK(view.offset() == 400);
    CHECK(child->placed.y == -400);

    paint(window, atlas, {100, 300});
    CHECK(view.offset() == 200);
    CHECK(child->placed.y == -200);
    CHECK(child->measurements == 2);

    child->preferred.height = 50;
    child->invalidate_layout();
    paint(window, atlas, {100, 300});
    CHECK(view.offset() == 0);
    CHECK(child->placed.height == 300);
    CHECK(child->measurements == 3);

    paint(window, atlas, {100, 300}, 2);
    CHECK(child->measurements == 4);
}

TEST_CASE("scroll.scroll_input_and_hit_testing") {
    const auto first = std::make_shared<scroll_probe>();
    const auto second = std::make_shared<scroll_probe>();
    const auto third = std::make_shared<scroll_probe>();
    first->preferred = second->preferred = third->preferred = {100, 100};
    const auto view = without_bars(aqr::column(aqr::element(first), aqr::element(second), aqr::element(third)));
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 100});
    aqr::detail::mouse_dispatcher input;

    CHECK(view.hit_test({10, 10}) == first);
    CHECK(!view.hit_test({10, 100}));
    CHECK(!view.hit_test({100, 10}));
    CHECK(!view.hit_test({-1, 10}));
    scroll_click(input, view, {10, 150});
    CHECK(second->presses == 0);

    CHECK(input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 100}}));
    paint(window, atlas, {100, 100});
    CHECK(view.offset() == 100);
    CHECK(view.hit_test({10, 10}) == second);
    scroll_click(input, view, {10, 10});
    CHECK(first->presses == 0);
    CHECK(second->presses == 1);
    CHECK(second->releases == 1);
    CHECK(first->measurements == 1);
    CHECK(second->measurements == 1);
    CHECK(third->measurements == 1);

    input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 1000}});
    paint(window, atlas, {100, 100});
    CHECK(view.offset() == 200);
    CHECK(view.hit_test({10, 10}) == third);
    input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, -1000}});
    paint(window, atlas, {100, 100});
    CHECK(view.offset() == 0);
    input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 110}, .scroll = {0, 50}});
    paint(window, atlas, {100, 100});
    CHECK(view.offset() == 0);
}

TEST_CASE("scroll.nested_scroll_consumes_unused_delta") {
    const auto child = std::make_shared<scroll_probe>();
    const auto filler = std::make_shared<scroll_probe>();
    filler->preferred = {100, 400};
    const auto inner = without_bars(aqr::element(child)).size(aqr::size{100, 100});
    const auto outer = without_bars(aqr::column(inner, aqr::element(filler)));
    const auto window = aqr::window(outer).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 200});
    aqr::detail::mouse_dispatcher input;

    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 450}});
    paint(window, atlas, {100, 200});
    CHECK(inner.offset() == 400);
    CHECK(outer.offset() == 50);
    CHECK(child->measurements == 1);
    CHECK(filler->measurements == 1);

    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, -100}});
    paint(window, atlas, {100, 200});
    CHECK(inner.offset() == 300);
    CHECK(outer.offset() == 50);
    CHECK(child->measurements == 1);
    CHECK(filler->measurements == 1);

    std::vector<std::shared_ptr<aqr::detail::node>> path;
    CHECK(outer.hit_path({10, 10}, path));
    CHECK(path.size() >= 3);
    const auto unused = path.front()->on_scroll(
        {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {12, 1000}}
    );
    CHECK(unused.x == 12);
    CHECK(unused.y == 750);
    CHECK(outer.offset() == 300);
}

TEST_CASE("scroll.batched_wheel_arranges_once_and_refreshes_before_press") {
    const auto first = std::make_shared<scroll_probe>();
    const auto second = std::make_shared<scroll_probe>();
    first->preferred = second->preferred = {100, 100};
    const auto view = without_bars(aqr::column(aqr::element(first), aqr::element(second)).spacing(0));
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 100});
    aqr::detail::mouse_dispatcher input;
    const auto arranged = second->arrangements;

    for (int i = 0; i < 20; ++i) {
        CHECK(input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 5}}, true));
    }

    CHECK(view.offset() == 100);
    CHECK(second->arrangements == arranged);
    scroll_click(input, view, {10, 10});
    CHECK(first->presses == 0);
    CHECK(second->presses == 1);
    CHECK(second->arrangements == arranged + 1);
    input.refresh(view);
    CHECK(second->arrangements == arranged + 1);
}

TEST_CASE("scroll.batched_wheel_breaks_when_pointer_moves_or_scroll_chains") {
    const auto child = std::make_shared<scroll_probe>();
    const auto filler = std::make_shared<scroll_probe>();
    const auto inner = without_bars(aqr::element(child)).size(aqr::size{100, 100});
    const auto outer = without_bars(aqr::column(inner, aqr::element(filler)).spacing(0));
    const auto window = aqr::window(outer).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 200});
    aqr::detail::mouse_dispatcher input;
    const auto arrived = child->arrangements;

    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 180}}, true);
    CHECK(inner.offset() == 180);
    CHECK(child->arrangements == arrived);
    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 20}, .scroll = {0, 200}}, true);
    CHECK(inner.offset() == 380);
    CHECK(child->arrangements == arrived + 1);
    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 20}, .scroll = {0, 70}}, true);
    CHECK(inner.offset() == 400);
    CHECK(outer.offset() == 50);
    CHECK(child->arrangements == arrived + 2);
    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 80}, .scroll = {0, 25}}, true);
    CHECK(inner.offset() == 400);
    CHECK(outer.offset() == 75);
}

TEST_CASE("scroll.batched_wheel_retargets_when_an_outer_view_scrolls_past_a_nested_view") {
    const auto first = without_bars(aqr::element(std::make_shared<scroll_probe>())).size(aqr::size{100, 100}).scroll_to(400);
    const auto second = without_bars(aqr::element(std::make_shared<scroll_probe>())).size(aqr::size{100, 100});
    const auto outer = without_bars(aqr::column(first, second, aqr::element(std::make_shared<scroll_probe>())).spacing(0));
    const auto window = aqr::window(outer).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 200});
    aqr::detail::mouse_dispatcher input;

    CHECK(first.offset() == 400);
    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 50}, .scroll = {0, 100}}, true);
    CHECK(outer.offset() == 100);
    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 50}, .scroll = {0, 25}}, true);
    CHECK(first.offset() == 400);
    CHECK(second.offset() == 25);
    CHECK(outer.offset() == 100);
}

TEST_CASE("scroll.reactive_size_and_replacement") {
    const auto child = std::make_shared<scroll_probe>();
    const auto replacement = std::make_shared<scroll_probe>();
    replacement->preferred = {60, 40};
    aqr::signal viewport = aqr::size{100, 80};
    const auto view = without_bars(aqr::element(child)).size(viewport);
    const auto window = aqr::window(aqr::column(view)).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {200, 200});
    CHECK(child->placed.width == 100);
    view.scroll_to(400);
    paint(window, atlas, {200, 200});
    CHECK(view.offset() == 400);

    viewport.set({120, 160});
    aqr::flush_updates();
    paint(window, atlas, {200, 200});
    CHECK(view.offset() == 340);
    CHECK(child->placed.width == 120);
    CHECK(child->measurements == 2);

    view.content(aqr::element(replacement));
    CHECK(child->unmounts == 1);
    paint(window, atlas, {200, 200});
    CHECK(view.offset() == 0);
    CHECK(replacement->measurements == 1);
    CHECK(replacement->placed.width == 120);
    CHECK(replacement->placed.height == 160);
    CHECK(view.describe() == "scroll_view[scroll_probe]");

    view.content(aqr::element{});
    paint(window, atlas, {200, 200});
    CHECK(replacement->unmounts == 1);
    CHECK(view.offset() == 0);
    CHECK(view.hit_test({10, 10}) != nullptr);
    CHECK(view.describe() == "scroll_view[empty]");
}

TEST_CASE("scroll.empty_view_and_invalid_values") {
    const auto view = without_bars(aqr::element{});
    const auto size = view.measure(1);
    CHECK(size.width == 320);
    CHECK(size.height == 240);
    view.arrange({10, 20, 100, 80});
    view.scroll_to(100);
    CHECK(view.offset() == 0);
    CHECK(!view.hit_test({10, 100}));
    CHECK(view.hit_test({10, 20}) != nullptr);

    CHECK_ABORTS(view.scroll_to(std::numeric_limits<float>::quiet_NaN()));
    CHECK_ABORTS(view.size(aqr::size{-1, 100}));
}

TEST_CASE("scroll.hover_and_repeated_scroll_before_paint") {
    const auto first = std::make_shared<scroll_probe>();
    const auto second = std::make_shared<scroll_probe>();
    const auto third = std::make_shared<scroll_probe>();
    first->preferred = second->preferred = third->preferred = {100, 100};
    const auto view = without_bars(aqr::column(aqr::element(first), aqr::element(second), aqr::element(third)));
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 100});
    aqr::detail::mouse_dispatcher input;
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {10, 10}});
    CHECK(first->enters == 1);
    CHECK(first->leaves == 0);

    input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 100}});
    CHECK(first->leaves == 1);
    CHECK(second->enters == 1);
    CHECK(view.hit_test({10, 10}) == second);
    input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 100}});
    CHECK(second->leaves == 1);
    CHECK(third->enters == 1);
    CHECK(view.hit_test({10, 10}) == third);
    CHECK(view.offset() == 200);
    scroll_click(input, view, {10, 10});
    CHECK(first->presses == 0);
    CHECK(second->presses == 0);
    CHECK(third->presses == 1);
    CHECK(first->measurements == 1);
    CHECK(second->measurements == 1);
    CHECK(third->measurements == 1);
    paint(window, atlas, {100, 100});
    CHECK(first->measurements == 1);
    CHECK(second->measurements == 1);
    CHECK(third->measurements == 1);
}

TEST_CASE("scroll.scroll_routing_through_wrappers") {
    const auto child = std::make_shared<scroll_probe>();
    const auto view = without_bars(aqr::element(child)).size(aqr::size{100, 100});
    aqr::signal visible = true;
    const auto content = aqr::column(aqr::themed(aqr::default_theme(), aqr::when(visible, [view] { return aqr::row(view); })));
    const auto window = aqr::window(content).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {200, 200});
    aqr::detail::mouse_dispatcher input;
    input.dispatch(content, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 120}});
    CHECK(view.offset() == 120);
    CHECK(child->placed.y == -120);
    CHECK(child->measurements == 1);

    visible.set(false);
    aqr::flush_updates();
    paint(window, atlas, {200, 200});
    input.dispatch(content, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {0, 120}});
    CHECK(view.offset() == 120);
    CHECK(child->unmounts == 1);
}

TEST_CASE("scroll.captured_button_release_outside_viewport") {
    int clicks = 0;
    auto style = aqr::resolve_style(aqr::button_style{}, aqr::default_theme());
    style.padding = aqr::insets{50, 50, 50, 50};
    const auto button = aqr::button("").style(style).on_click([&] { ++clicks; });
    const auto view = without_bars(button);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 50});
    aqr::detail::mouse_dispatcher input;
    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {10, 10}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::release, .position = {10, 75}, .button = aqr::mouse_button::left});
    CHECK(clicks == 0);
    scroll_click(input, view, {10, 10});
    CHECK(clicks == 1);
}

TEST_CASE("scroll.captured_handler_release_outside_viewport") {
    std::vector<aqr::mouse_event_type> seen;
    std::optional<aqr::point> released;
    const auto area = aqr::draw(aqr::size{200, 100}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}).on_mouse([&](const aqr::mouse_event& event, aqr::rect) {
        if (event.type != aqr::mouse_event_type::enter && event.type != aqr::mouse_event_type::leave) {
            seen.push_back(event.type);
        }

        if (event.type == aqr::mouse_event_type::release) {
            released = event.position;
        }

        return event.type == aqr::mouse_event_type::press;
    });
    const auto view = without_bars(area);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 50});
    aqr::detail::mouse_dispatcher input;
    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {10, 10}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::release, .position = {10, 75}, .button = aqr::mouse_button::left});
    CHECK(seen == std::vector{aqr::mouse_event_type::press, aqr::mouse_event_type::release});
    CHECK(released == aqr::point{10, 75});
}

TEST_CASE("scroll.captured_slider_drag_outside_viewport") {
    int value = 0;
    auto style = aqr::resolve_style(aqr::slider_style{}, aqr::default_theme());
    style.width = 200;
    style.height = 40;
    style.thumb_radius = 10;
    const auto slider = aqr::slider(0, 0, 100).style(style).on_change([&](int next) { value = next; });
    const auto view = without_bars(slider);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 20});
    aqr::detail::mouse_dispatcher input;
    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {10, 5}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {190, 50}});
    CHECK(value == 100);
    input.dispatch(view, {.type = aqr::mouse_event_type::release, .position = {190, 50}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {10, 10}});
    CHECK(value == 100);
}

TEST_CASE("scroll.paint_restores_parent_clip") {
    const auto child = std::make_shared<scroll_probe>();
    const auto sibling = std::make_shared<scroll_probe>();
    sibling->preferred = {100, 20};
    const auto view = without_bars(aqr::element(child)).size(aqr::size{100, 80});
    const auto window = aqr::window(aqr::column(view, aqr::element(sibling))).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    aqr::paint_window(window, {100, 200}, frame);
    CHECK(frame.batches().size() == 2);

    if (frame.batches().size() != 2) {
        return;
    }

    const auto clip = frame.batches()[0].clip;
    CHECK(clip.has_value());

    // The clip reaches a focus ring past each edge with nothing scrolled out: the top and both sides.
    if (clip) {
        CHECK(clip->x == -8);
        CHECK(clip->y == -8);
        CHECK(clip->width == 216);
        CHECK(clip->height == 168);
    }

    CHECK(!frame.batches()[1].clip);
}

TEST_CASE("scroll.clip_keeps_focus_rings_where_nothing_is_scrolled_out") {
    const auto clip_after = [](float offset) -> std::optional<aqr::rect> {
        const auto child = std::make_shared<scroll_probe>();
        const auto view = without_bars(aqr::element(child)).size(aqr::size{100, 80}).scroll_to(offset);
        const auto window = aqr::window(view).padding(aqr::insets{});
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(window, {100, 80}, frame);
        return frame.batches().empty() ? std::nullopt : frame.batches()[0].clip;
    };
    const float reach = aqr::default_theme().focus_ring_offset + aqr::default_theme().focus_ring_width;

    const auto middle = clip_after(200);
    CHECK((middle && middle->y == 0 && middle->height == 80));
    CHECK((middle && middle->x == -reach && middle->width == 100 + reach * 2));

    const auto end = clip_after(10000);
    CHECK((end && end->y == 0 && end->height == 80 + reach));
}

TEST_CASE("scroll.manual_layout_scroll_skips_measurement") {
    const auto child = std::make_shared<scroll_probe>();
    const auto view = without_bars(aqr::element(child)).size(aqr::size{100, 100});
    const auto root = aqr::themed(aqr::default_theme(), aqr::column(view));
    const auto measured = root.measure(1);
    CHECK(measured.width == 100);
    CHECK(measured.height == 100);
    root.arrange({10, 20, 100, 100});
    CHECK(child->measurements == 1);
    CHECK(child->placed.y == 20);
    aqr::glyph_atlas atlas;
    aqr::canvas initial_frame(atlas, 1);
    root.paint(initial_frame);
    aqr::detail::mouse_dispatcher input;

    input.dispatch(root, {.type = aqr::mouse_event_type::scroll, .position = {20, 30}, .scroll = {0, 50}});
    CHECK(view.offset() == 50);
    CHECK(child->placed.y == -30);
    input.dispatch(root, {.type = aqr::mouse_event_type::scroll, .position = {20, 30}, .scroll = {0, 90}});
    CHECK(view.offset() == 140);
    CHECK(child->placed.y == -120);
    input.dispatch(root, {.type = aqr::mouse_event_type::scroll, .position = {20, 30}, .scroll = {0, -40}});
    CHECK(view.offset() == 100);
    CHECK(child->placed.y == -80);
    CHECK(child->measurements == 1);
    CHECK(root.hit_test({20, 30}) == child);

    aqr::canvas final_frame(atlas, 1);
    root.paint(final_frame);
    CHECK(!final_frame.instances().empty());

    if (!final_frame.instances().empty()) {
        CHECK(final_frame.instances()[0].rect[1] == -80);
    }

    CHECK(child->measurements == 1);
}

TEST_CASE("scroll.same_slider_target_updates_thumb_hover") {
    auto style = aqr::resolve_style(aqr::slider_style{}, aqr::default_theme());
    style.width = 100;
    style.height = 200;
    style.thumb_radius = 10;
    style.thumb = aqr::rgb(0x112233);
    style.hover_thumb = aqr::rgb(0xaabbcc);
    const auto slider = aqr::slider(50, 0, 100).style(style);
    const auto view = without_bars(slider);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 100});
    aqr::detail::mouse_dispatcher input;
    const aqr::point pointer{50, 60};
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = pointer});
    const auto target = view.hit_test(pointer);
    const auto expect_thumb = [&](aqr::color expected) {
        aqr::canvas frame(atlas, 1);
        view.paint(frame);
        CHECK(!frame.instances().empty());

        if (frame.instances().empty()) {
            return;
        }

        const auto thumb = std::ranges::find_if(frame.instances(), [](const auto& instance) {
            return instance.rect[2] == 20 && instance.rect[3] == 20;
        });
        CHECK(thumb != frame.instances().end());

        if (thumb != frame.instances().end()) {
            CHECK(thumb->color[0] == expected.r);
            CHECK(thumb->color[1] == expected.g);
            CHECK(thumb->color[2] == expected.b);
            CHECK(thumb->color[3] == expected.a);
        }
    };
    expect_thumb(*style.thumb);

    view.scroll_to(40);
    CHECK(input.refresh(view));
    CHECK(view.hit_test(pointer) == target);
    expect_thumb(*style.hover_thumb);

    view.scroll_to(80);
    CHECK(input.refresh(view));
    CHECK(view.hit_test(pointer) == target);
    expect_thumb(*style.thumb);
}

bool scroll_same_color(const aqr::draw_instance& instance, aqr::color color) {
    return instance.color[0] == color.r && instance.color[1] == color.g && instance.color[2] == color.b && instance.color[3] == color.a;
}

bool has_rect(const aqr::canvas& frame, aqr::color color, aqr::rect bounds) {
    return std::ranges::any_of(frame.instances(), [&](const auto& instance) {
        return scroll_same_color(instance, color) && instance.rect[0] == bounds.x && instance.rect[1] == bounds.y &&
               instance.rect[2] == bounds.width && instance.rect[3] == bounds.height;
    });
}

void expect_offset(const aqr::scroll_view& view, float x, float y) {
    const auto offset = view.scroll_offset();
    CHECK(std::abs(offset.x - x) < 0.001f);
    CHECK(std::abs(offset.y - y) < 0.001f);
    CHECK(std::abs(view.offset() - y) < 0.001f);
}

aqr::scroll_view_style bar_style() {
    auto style = aqr::resolve_style(aqr::scroll_view_style{}, aqr::default_theme());
    style.track = aqr::rgb(0x102030);
    style.thumb = aqr::rgb(0x405060);
    style.hover_thumb = aqr::rgb(0x708090);
    style.pressed_thumb = aqr::rgb(0xa0b0c0);
    return style;
}

TEST_CASE("scroll.horizontal_and_diagonal_offsets") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 400};
    const auto view = aqr::scroll_view(aqr::element(child));
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    aqr::detail::mouse_dispatcher input;

    CHECK(input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {25, 40}}));
    expect_offset(view, 25, 40);
    CHECK(child->placed.x == -25);
    CHECK(child->placed.y == -40);
    CHECK(child->measurements == 1);

    view.scroll_to(aqr::point{40, 60});
    paint(window, atlas, {100, 80});
    expect_offset(view, 40, 60);
    CHECK(child->placed.x == -40);
    CHECK(child->placed.y == -60);
    view.scroll_to(120);
    paint(window, atlas, {100, 80});
    expect_offset(view, 40, 120);

    view.scroll_to(5000, -30);
    paint(window, atlas, {100, 80});
    expect_offset(view, 410, 0);
    CHECK(child->measurements == 1);
    input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {500, 500}});
    expect_offset(view, 410, 330);

    std::vector<std::shared_ptr<aqr::detail::node>> path;
    CHECK(view.hit_path({10, 10}, path));
    const auto unused = path.front()->on_scroll(
        {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {50, 60}}
    );
    CHECK(unused.x == 50);
    CHECK(unused.y == 60);
    CHECK(child->measurements == 1);

    CHECK_ABORTS(view.scroll_to(aqr::point{std::numeric_limits<float>::quiet_NaN(), 0}));
}

TEST_CASE("scroll.nested_horizontal_and_diagonal_scroll") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 500};
    const auto filler = std::make_shared<scroll_probe>();
    filler->preferred = {600, 400};
    const auto inner = aqr::scroll_view(aqr::element(child)).size(aqr::size{100, 100});
    const auto outer = aqr::scroll_view(aqr::column(inner, aqr::element(filler)));
    const auto window = aqr::window(outer).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {200, 200});
    aqr::detail::mouse_dispatcher input;

    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {450, 450}});
    expect_offset(inner, 410, 410);
    expect_offset(outer, 40, 40);
    input.dispatch(outer, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {-500, -100}});
    expect_offset(inner, 0, 310);
    expect_offset(outer, 0, 40);
    CHECK(child->measurements == 1);
    CHECK(filler->measurements == 1);
}

TEST_CASE("scroll.bar_visibility_and_geometry") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 400};
    const auto style = bar_style();
    const auto view = aqr::scroll_view(aqr::element(child)).style(style);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(window, {100, 80}, frame);
    CHECK(!has_rect(frame, *style.track, {90, 0, 10, 70}));
    CHECK(!has_rect(frame, *style.track, {0, 70, 90, 10}));
    CHECK(!has_rect(frame, *style.track, {90, 70, 10, 10}));
    CHECK(has_rect(frame, *style.thumb, {93, 0, 4, 24}));
    CHECK(has_rect(frame, *style.thumb, {0, 73, 24, 4}));
    CHECK(frame.instances().size() == 3);
    CHECK((!frame.batches().empty() && frame.batches()[0].clip.has_value()));

    if (!frame.batches().empty() && frame.batches()[0].clip) {
        const auto clip = *frame.batches()[0].clip;
        CHECK(clip.x == -4);
        CHECK(clip.y == -4);
        CHECK(clip.width == 94);
        CHECK(clip.height == 74);
    }

    aqr::detail::mouse_dispatcher input;
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {95, 75}});
    aqr::canvas active_frame(atlas, 1);
    view.paint(active_frame);
    CHECK(has_rect(active_frame, *style.track, {90, 0, 10, 70}));
    CHECK(has_rect(active_frame, *style.track, {0, 70, 90, 10}));
    CHECK(!has_rect(active_frame, *style.track, {90, 70, 10, 10}));
    CHECK(has_rect(active_frame, *style.thumb, {90, 0, 10, 24}));
    CHECK(has_rect(active_frame, *style.thumb, {0, 70, 24, 10}));
    CHECK(active_frame.instances().size() == 5);
    input.dispatch(view, {.type = aqr::mouse_event_type::leave});

    view.scroll_to(410, 330);
    aqr::canvas end_frame(atlas, 2);
    aqr::paint_window(window, {100, 80}, end_frame);
    CHECK(has_rect(end_frame, *style.thumb, {186, 92, 8, 48}));
    CHECK(has_rect(end_frame, *style.thumb, {132, 146, 48, 8}));

    child->preferred = {200, 70};
    child->invalidate_layout();
    view.scroll_to(0, 0);
    aqr::canvas horizontal_frame(atlas, 1);
    aqr::paint_window(window, {100, 80}, horizontal_frame);
    CHECK(!has_rect(horizontal_frame, *style.track, {0, 70, 100, 10}));
    CHECK(has_rect(horizontal_frame, *style.thumb, {0, 73, 50, 4}));
    CHECK(horizontal_frame.instances().size() == 2);

    child->preferred = {100, 80};
    child->invalidate_layout();
    aqr::canvas fitting_frame(atlas, 1);
    aqr::paint_window(window, {100, 80}, fitting_frame);
    CHECK(fitting_frame.instances().size() == 1);
    expect_offset(view, 0, 0);
    CHECK(view.hit_test({95, 75}) == child);
}

TEST_CASE("scroll.track_clicks_and_bar_input_priority") {
    int clicks = 0;
    auto button_style = aqr::resolve_style(aqr::button_style{}, aqr::default_theme());
    button_style.padding = aqr::insets{250, 200, 250, 200};
    const auto button = aqr::button("").style(button_style).on_click([&] { ++clicks; });
    const auto view = aqr::scroll_view(button);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    aqr::detail::mouse_dispatcher input;

    const auto content_target = view.hit_test({10, 10});
    CHECK(content_target != view.hit_test({95, 10}));
    CHECK(content_target != view.hit_test({10, 75}));
    CHECK(content_target != view.hit_test({95, 75}));
    scroll_click(input, view, {60, 75});
    expect_offset(view, 90, 0);
    scroll_click(input, view, {95, 60});
    expect_offset(view, 90, 70);
    scroll_click(input, view, {5, 75});
    expect_offset(view, 0, 70);
    scroll_click(input, view, {95, 5});
    expect_offset(view, 0, 0);
    scroll_click(input, view, {95, 75});
    CHECK(clicks == 0);
    scroll_click(input, view, {10, 10});
    CHECK(clicks == 1);

    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {10, 10}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::release, .position = {60, 75}, .button = aqr::mouse_button::left});
    CHECK(clicks == 1);
}

TEST_CASE("scroll.bar_drag_capture_and_cancel") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 400};
    const auto view = aqr::scroll_view(aqr::element(child));
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    aqr::detail::mouse_dispatcher input;

    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {10, 75}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {1000, 75}});
    expect_offset(view, 410, 0);
    input.dispatch(view, {.type = aqr::mouse_event_type::release, .position = {1000, 75}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {10, 75}});
    expect_offset(view, 410, 0);

    view.scroll_to(0, 0);
    input.refresh(view);
    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {95, 10}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::release, .position = {95, 1000}, .button = aqr::mouse_button::left});
    expect_offset(view, 0, 330);
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {95, 10}});
    expect_offset(view, 0, 330);
    CHECK(child->measurements == 1);

    view.scroll_to(0, 0);
    input.refresh(view);
    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {10, 75}, .button = aqr::mouse_button::left});
    input.dispatch(view, {.type = aqr::mouse_event_type::cancel, .position = {10, 75}});
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {80, 75}});
    expect_offset(view, 0, 0);

    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {10, 75}, .button = aqr::mouse_button::left});
    const auto replacement = std::make_shared<scroll_probe>();
    replacement->preferred = {800, 400};
    view.content(aqr::element(replacement));
    paint(window, atlas, {100, 80});
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {80, 75}});
    expect_offset(view, 0, 0);
    input.dispatch(view, {.type = aqr::mouse_event_type::release, .position = {80, 75}, .button = aqr::mouse_button::left});
    CHECK(child->unmounts == 1);
}

TEST_CASE("scroll.bar_style_and_theme_updates") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 400};
    const auto style = bar_style();
    const auto view = aqr::scroll_view(aqr::element(child)).style(style);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    aqr::detail::mouse_dispatcher input;
    input.dispatch(view, {.type = aqr::mouse_event_type::move, .position = {95, 10}});
    aqr::canvas hover_frame(atlas, 1);
    view.paint(hover_frame);
    CHECK(has_rect(hover_frame, *style.hover_thumb, {90, 0, 10, 24}));
    input.dispatch(view, {.type = aqr::mouse_event_type::press, .position = {95, 10}, .button = aqr::mouse_button::left});
    aqr::canvas pressed_frame(atlas, 1);
    view.paint(pressed_frame);
    CHECK(has_rect(pressed_frame, *style.pressed_thumb, {90, 0, 10, 24}));
    input.dispatch(view, {.type = aqr::mouse_event_type::cancel, .position = {95, 10}});
    aqr::canvas cancelled_frame(atlas, 1);
    view.paint(cancelled_frame);
    CHECK(has_rect(cancelled_frame, *style.thumb, {93, 0, 4, 24}));

    aqr::signal theme = aqr::light_theme();
    const auto themed_child = std::make_shared<scroll_probe>();
    themed_child->preferred.width = 90;
    const auto themed = aqr::scroll_view(aqr::element(themed_child));
    const auto themed_window = aqr::window(themed).theme(theme).padding(aqr::insets{});
    paint(themed_window, atlas, {100, 80});
    theme.update([](aqr::theme& value) {
        value.colors.control = aqr::rgb(0x253647);
        value.colors.track = aqr::rgb(0x58697a);
    });
    aqr::flush_updates();
    aqr::canvas themed_frame(atlas, 1);
    aqr::paint_window(themed_window, {100, 80}, themed_frame);
    CHECK(!has_rect(themed_frame, theme().colors.control, {90, 0, 10, 80}));
    CHECK(has_rect(themed_frame, theme().colors.track, {93, 0, 4, 24}));
    aqr::detail::mouse_dispatcher themed_input;
    themed_input.dispatch(themed, {.type = aqr::mouse_event_type::move, .position = {95, 10}});
    aqr::canvas themed_hover_frame(atlas, 1);
    themed.paint(themed_hover_frame);
    CHECK(has_rect(themed_hover_frame, theme().colors.control, {90, 0, 10, 80}));
    CHECK(has_rect(themed_hover_frame, theme().colors.accent_hover, {90, 0, 10, 24}));
    CHECK(themed_child->measurements == 1);
}

TEST_CASE("scroll.bar_drag_stops_after_unmount") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 400};
    const auto view = aqr::scroll_view(aqr::element(child));
    aqr::signal visible = true;
    const auto root = aqr::when(visible, [view] { return view; });
    const auto window = aqr::window(root).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    aqr::detail::mouse_dispatcher input;
    input.dispatch(root, {.type = aqr::mouse_event_type::press, .position = {10, 75}, .button = aqr::mouse_button::left});

    visible.set(false);
    aqr::flush_updates();
    paint(window, atlas, {100, 80});
    CHECK(child->unmounts == 1);
    visible.set(true);
    aqr::flush_updates();
    paint(window, atlas, {100, 80});
    input.dispatch(root, {.type = aqr::mouse_event_type::move, .position = {80, 75}});
    expect_offset(view, 0, 0);
    input.dispatch(root, {.type = aqr::mouse_event_type::press, .position = {10, 75}, .button = aqr::mouse_button::left});
    input.dispatch(root, {.type = aqr::mouse_event_type::move, .position = {80, 75}});
    expect_offset(view, 410, 0);
    input.dispatch(root, {.type = aqr::mouse_event_type::release, .position = {80, 75}, .button = aqr::mouse_button::left});
}

TEST_CASE("scroll.reserved_gutters_expose_edge_child") {
    const auto top = std::make_shared<scroll_probe>();
    top->preferred = {500, 395};
    const auto left = std::make_shared<scroll_probe>();
    left->preferred = {495, 5};
    const auto edge = std::make_shared<scroll_probe>();
    edge->preferred = {5, 5};
    const auto view = aqr::scroll_view(aqr::column(aqr::element(top), aqr::row(aqr::element(left), aqr::element(edge))));
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    view.scroll_to(10000, 10000);
    paint(window, atlas, {100, 80});
    expect_offset(view, 410, 330);
    CHECK(edge->placed.x == 85);
    CHECK(edge->placed.y == 65);
    CHECK(view.hit_test({87, 67}) == edge);
    aqr::detail::mouse_dispatcher input;
    scroll_click(input, view, {87, 67});
    CHECK(edge->presses == 1);
    CHECK(edge->releases == 1);
    CHECK(top->measurements == 1);
    CHECK(left->measurements == 1);
    CHECK(edge->measurements == 1);
}

TEST_CASE("scroll.one_bar_can_require_the_other") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {100, 500};
    const auto style = bar_style();
    const auto view = aqr::scroll_view(aqr::element(child)).style(style);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    aqr::canvas vertical_frame(atlas, 1);
    aqr::paint_window(window, {100, 80}, vertical_frame);
    CHECK(has_rect(vertical_frame, *style.thumb, {93, 0, 4, 24}));
    CHECK(has_rect(vertical_frame, *style.thumb, {0, 73, 81, 4}));
    view.scroll_to(10000, 10000);
    paint(window, atlas, {100, 80});
    expect_offset(view, 10, 430);

    child->preferred = {500, 80};
    child->invalidate_layout();
    paint(window, atlas, {100, 80});
    view.scroll_to(10000, 10000);
    paint(window, atlas, {100, 80});
    expect_offset(view, 410, 10);

    child->preferred = {90, 70};
    child->invalidate_layout();
    aqr::canvas fitting_frame(atlas, 1);
    aqr::paint_window(window, {100, 80}, fitting_frame);
    expect_offset(view, 0, 0);
    CHECK(fitting_frame.instances().size() == 1);
    CHECK(child->placed.width == 100);
    CHECK(child->placed.height == 80);
}

TEST_CASE("scroll.theme_scroll_sizes") {
    auto initial = aqr::light_theme();
    initial.scroll_bar_width = 12;
    initial.scroll_min_thumb_length = 48;
    initial.scroll_idle_bar_width = 6;
    initial.scroll_view_size = {180, 140};
    aqr::signal source = initial;
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 400};
    const auto view = aqr::scroll_view(aqr::element(child));
    aqr::detail::element_access::mount(view, source);
    const auto size = view.measure(1);
    CHECK(size.width == 180);
    CHECK(size.height == 140);
    view.arrange({0, 0, size.width, size.height});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    view.paint(frame);
    CHECK(has_rect(frame, initial.colors.track, {171, 0, 6, 48}));
    view.scroll_to(10000, 10000);
    expect_offset(view, 332, 272);

    source.update([](aqr::theme& theme) {
        theme.scroll_bar_width = 16;
        theme.scroll_min_thumb_length = 64;
        theme.scroll_idle_bar_width = 8;
        theme.scroll_view_size = {220, 160};
    });
    aqr::flush_updates();
    const auto changed = view.measure(1);
    CHECK(changed.width == 220);
    CHECK(changed.height == 160);
    view.arrange({0, 0, changed.width, changed.height});
    view.scroll_to(0, 0);
    aqr::canvas changed_frame(atlas, 1);
    view.paint(changed_frame);
    CHECK(has_rect(changed_frame, source().colors.track, {208, 0, 8, 64}));
    view.scroll_to(10000, 10000);
    expect_offset(view, 296, 256);

    view.size(aqr::size{50, 60});
    source.update([](aqr::theme& theme) { theme.scroll_view_size = {300, 200}; });
    aqr::flush_updates();
    const auto explicit_size = view.measure(1);
    CHECK(explicit_size.width == 50);
    CHECK(explicit_size.height == 60);
}

TEST_CASE("scroll.style_unmount_does_not_reattach_child") {
    const auto child = std::make_shared<scroll_probe>();
    const auto view = aqr::scroll_view(aqr::element(child));
    const auto requested_updates = aqr::detail::element_access::updates(view);
    bool requested_unmount = false;
    view.style([&]() {
        const auto source = aqr::current_theme();
        if (!requested_unmount) {
            requested_unmount = true;
            aqr::detail::element_access::unmount(view);
        }

        return aqr::resolve_style(aqr::scroll_view_style{}, source);
    });
    aqr::detail::element_access::mount(view, aqr::signal<aqr::theme>(aqr::default_theme()));
    CHECK(requested_unmount);
    CHECK(child->mounts == 0);
    CHECK(child->unmounts == 1);
    CHECK(aqr::detail::element_access::updates(aqr::element(child)) != requested_updates);
    CHECK(aqr::detail::element_access::updates(aqr::element(child)) != aqr::detail::element_access::updates(view));
}

TEST_CASE("scroll.vertical_direction_fits_width") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {50, 400};
    aqr::signal direction = aqr::scroll_direction::vertical;
    const auto view = aqr::scroll_view(aqr::element(child)).style(bar_style()).direction(direction);
    CHECK(view.describe() == "scroll_view(vertical)[scroll_probe]");
    const auto width = view.measure_width(1);
    CHECK(width.min == 0);
    CHECK(width.preferred == 60);
    CHECK(width.stretch == 1);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    CHECK(child->placed.x == 0);
    CHECK(child->placed.width == 90);
    CHECK(child->placed.height == 400);

    aqr::detail::mouse_dispatcher input;
    input.dispatch(view, {.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {25, 40}});
    expect_offset(view, 0, 40);
    std::vector<std::shared_ptr<aqr::detail::node>> path;
    CHECK(view.hit_path({10, 10}, path));
    const auto unused = path.front()->on_scroll({.type = aqr::mouse_event_type::scroll, .position = {10, 10}, .scroll = {30, 0}});
    CHECK(unused.x == 30);
    CHECK(unused.y == 0);
    view.scroll_to(50, 40);
    paint(window, atlas, {100, 80});
    expect_offset(view, 0, 40);

    child->preferred = {50, 60};
    child->invalidate_layout();
    paint(window, atlas, {100, 80});
    CHECK(child->placed.width == 100);
    CHECK(child->placed.height == 80);

    direction.set(aqr::scroll_direction::both);
    aqr::flush_updates();
    paint(window, atlas, {100, 80});
    CHECK(view.describe() == "scroll_view[scroll_probe]");
    CHECK(child->placed.width == 100);
}

TEST_CASE("scroll.horizontal_direction_fits_height") {
    const auto child = std::make_shared<scroll_probe>();
    child->preferred = {500, 30};
    const auto view = aqr::scroll_view(aqr::element(child)).style(bar_style()).direction(aqr::scroll_direction::horizontal);
    CHECK(view.describe() == "scroll_view(horizontal)[scroll_probe]");
    const auto height = view.measure_height(100, 1);
    CHECK(height.min == 0);
    CHECK(height.preferred == 40);
    const auto window = aqr::window(view).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    paint(window, atlas, {100, 80});
    CHECK(child->placed.y == 0);
    CHECK(child->placed.width == 500);
    CHECK(child->placed.height == 70);

    view.scroll_to(60, 30);
    paint(window, atlas, {100, 80});
    expect_offset(view, 60, 0);

    child->preferred = {500, 4000};
    child->invalidate_layout();
    CHECK(view.measure_height(100, 1).preferred == 240);
    CHECK(aqr::detail::window_size_limits(window, 1).min.height == 0);
    paint(window, atlas, {100, 80});
    CHECK(child->placed.height == 70);
    expect_offset(view, 60, 0);
}
