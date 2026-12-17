#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
#include "widgets_helpers.hpp"

using namespace std::chrono_literals;

namespace {

constexpr auto transition_t0 = std::chrono::steady_clock::time_point{};
constexpr aqr::color transition_black = aqr::rgb(0x000000);
constexpr aqr::color transition_white = aqr::rgb(0xffffff);
constexpr aqr::tween transition_linear{.duration = 100ms, .curve = aqr::linear};

struct transition_fixture {
    aqr::signal<aqr::color> background{transition_black};
    aqr::signal<float> padding{4};
    aqr::text_button button;
    aqr::window shown;
    aqr::glyph_atlas atlas;

    explicit transition_fixture(std::function<aqr::element(aqr::element)> wrap = {})
        : button(aqr::button("Go").style([background = background, padding = padding] {
              return aqr::button_style{.padding = aqr::insets{.top = padding()}, .background = background()};
          })),
          shown(aqr::window(wrap ? wrap(button) : aqr::element(button))) {
        paint();
    }

    void paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
    }

    const aqr::button_style& style() const { return static_cast<aqr::detail::styled_node<aqr::button_style>&>(*node_of(button)).style; }

    void advance(std::chrono::steady_clock::time_point now) {
        aqr::advance_animations(now);
        aqr::flush_updates();
    }

    void settle() {
        advance(transition_t0 + 10s);
        advance(transition_t0 + 20s);
    }
};

bool transition_near(aqr::color left, aqr::color right) {
    constexpr float tolerance = 1e-3f;
    return std::abs(left.r - right.r) < tolerance && std::abs(left.g - right.g) < tolerance && std::abs(left.b - right.b) < tolerance &&
           std::abs(left.a - right.a) < tolerance;
}

}

TEST_CASE("transition.blends_paint_fields") {
    transition_fixture app;
    app.button.transition(transition_linear);
    app.background.set(transition_white);
    aqr::flush_updates();
    CHECK(transition_near(*app.style().background, transition_black));
    app.advance(transition_t0);
    app.advance(transition_t0 + 50ms);
    CHECK(transition_near(*app.style().background, transition_black.mix(transition_white, 0.5f)));
    app.advance(transition_t0 + 100ms);
    CHECK(*app.style().background == transition_white);
    CHECK(!aqr::animations_running());
}

TEST_CASE("transition.without_motion_changes_at_once") {
    transition_fixture app;
    app.background.set(transition_white);
    aqr::flush_updates();
    CHECK(*app.style().background == transition_white);
    CHECK(!aqr::animations_running());
}

TEST_CASE("transition.layout_fields_change_at_once") {
    transition_fixture app;
    app.button.transition(transition_linear);
    app.padding.set(10);
    app.background.set(transition_white);
    aqr::flush_updates();
    CHECK(app.style().padding->top == 10);
    CHECK(transition_near(*app.style().background, transition_black));
    CHECK(aqr::animations_running());
    app.settle();
}

TEST_CASE("transition.interruption_starts_from_the_shown_style") {
    transition_fixture app;
    app.button.transition(transition_linear);
    app.background.set(transition_white);
    aqr::flush_updates();
    app.advance(transition_t0);
    app.advance(transition_t0 + 50ms);
    const aqr::color halfway = *app.style().background;
    app.background.set(transition_black);
    aqr::flush_updates();
    CHECK(transition_near(*app.style().background, halfway));
    app.advance(transition_t0 + 60ms);
    app.advance(transition_t0 + 110ms);
    CHECK(transition_near(*app.style().background, halfway.mix(transition_black, 0.5f)));
    app.settle();
    CHECK(*app.style().background == transition_black);
}

TEST_CASE("transition.springs_do_not_overshoot") {
    transition_fixture app;
    app.button.transition(aqr::spring{.response = 100ms, .damping_ratio = 0.2f});
    app.background.set(aqr::rgb(0x808080));
    aqr::flush_updates();
    const float start = app.style().background->r;
    float most = 0;

    for (int frame = 0; frame < 60; ++frame) {
        app.advance(transition_t0 + frame * 5ms);
        most = std::max(most, app.style().background->r);
    }

    CHECK(most <= aqr::rgb(0x808080).r);
    CHECK(start == 0);
    app.settle();
}

TEST_CASE("transition.first_style_does_not_animate") {
    aqr::signal<aqr::color> background{transition_black};
    const auto button = aqr::button("Go").transition(transition_linear).style([background] { return aqr::button_style{.background = background()}; });
    background.set(transition_white);
    aqr::glyph_atlas atlas;
    const auto shown = aqr::window(button);
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {400, 300}, frame);
    CHECK(static_cast<aqr::detail::styled_node<aqr::button_style>&>(*node_of(button)).style.background == transition_white);
    CHECK(!aqr::animations_running());
}

TEST_CASE("transition.inherited_motion") {
    const aqr::signal<aqr::style_transition> motion{aqr::style_transition{.how = transition_linear}};
    transition_fixture app([motion](aqr::element content) { return aqr::provide(motion, std::move(content)); });
    app.background.set(transition_white);
    aqr::flush_updates();
    CHECK(transition_near(*app.style().background, transition_black));
    app.settle();
    CHECK(*app.style().background == transition_white);
}

TEST_CASE("transition.own_motion_overrides_inherited") {
    const aqr::signal<aqr::style_transition> motion{aqr::style_transition{.how = transition_linear}};
    transition_fixture app([motion](aqr::element content) { return aqr::provide(motion, std::move(content)); });
    app.button.transition(std::nullopt);
    app.background.set(transition_white);
    aqr::flush_updates();
    CHECK(*app.style().background == transition_white);
    CHECK(!aqr::animations_running());
}

TEST_CASE("transition.theme_change_animates") {
    aqr::signal<aqr::theme> theme{aqr::theme{}};
    const auto button = aqr::button("Go").transition(transition_linear);
    aqr::glyph_atlas atlas;
    const auto shown = aqr::window(button).theme(theme);
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {400, 300}, frame);
    const auto& style = static_cast<aqr::detail::styled_node<aqr::button_style>&>(*node_of(button)).style;
    const aqr::color before = *style.background;
    auto next = aqr::theme{};
    next.colors.control = transition_black;
    theme.set(next);
    aqr::flush_updates();
    CHECK(transition_near(*style.background, before));
    aqr::advance_animations(transition_t0);
    aqr::advance_animations(transition_t0 + 50ms);
    aqr::flush_updates();
    CHECK(transition_near(*style.background, before.mix(transition_black, 0.5f)));
    aqr::advance_animations(transition_t0 + 100ms);
    aqr::flush_updates();
    CHECK(*style.background == transition_black);
}

TEST_CASE("transition.unmount_finishes_the_transition") {
    aqr::signal<bool> visible{true};
    aqr::signal<aqr::color> background{transition_black};
    const auto button = aqr::button("Go").transition(transition_linear).style([background] { return aqr::button_style{.background = background()}; });
    aqr::glyph_atlas atlas;
    const auto shown = aqr::window(aqr::when(visible, [button] { return aqr::element(button); }));
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, {400, 300}, frame);
    background.set(transition_white);
    aqr::flush_updates();
    CHECK(aqr::animations_running());
    visible.set(false);
    aqr::flush_updates();
    CHECK(static_cast<aqr::detail::styled_node<aqr::button_style>&>(*node_of(button)).style.background == transition_white);
    aqr::advance_animations(transition_t0);
    CHECK(!aqr::animations_running());
}

TEST_CASE("transition.state_fade_follows_its_flag") {
    int changes = 0;
    const aqr::state_fade fade([&changes] { ++changes; });
    CHECK(fade() == 0);
    fade.set(true, std::nullopt);
    aqr::flush_updates();
    CHECK(fade() == 1);
    const int jumped = changes;
    fade.set(false, transition_linear);
    aqr::advance_animations(transition_t0);
    aqr::advance_animations(transition_t0 + 25ms);
    aqr::flush_updates();
    CHECK(std::abs(fade() - 0.75f) < 1e-3f);
    CHECK(changes > jumped);
    aqr::advance_animations(transition_t0 + 100ms);
    aqr::flush_updates();
    CHECK(fade() == 0);
}

TEST_CASE("transition.button_hover_fades") {
    const auto button = aqr::button("Go").transition(transition_linear).style([] {
        return aqr::button_style{.background = transition_black, .hover_background = transition_white};
    });
    aqr::glyph_atlas atlas;
    const auto shown = aqr::window(button);
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, {400, 300}, first);
    const auto fill = [&] {
        aqr::canvas frame(atlas, 1);
        button.paint(frame);
        const auto& drawn = frame.instances().front();
        return aqr::color{drawn.color[0], drawn.color[1], drawn.color[2], drawn.color[3]};
    };
    aqr::detail::mouse_dispatcher input;
    const auto bounds = node_of(button)->bounds();
    mouse(input, shown.content(), aqr::mouse_event_type::move, {bounds.x + 2, bounds.y + 2});
    CHECK(fill() == transition_black);
    aqr::advance_animations(transition_t0);
    aqr::advance_animations(transition_t0 + 50ms);
    aqr::flush_updates();
    CHECK(transition_near(fill(), transition_black.mix(transition_white, 0.5f)));
    aqr::advance_animations(transition_t0 + 100ms);
    aqr::flush_updates();
    CHECK(fill() == transition_white);
    mouse(input, shown.content(), aqr::mouse_event_type::move, {399, 299});
    aqr::advance_animations(transition_t0 + 200ms);
    aqr::advance_animations(transition_t0 + 250ms);
    aqr::flush_updates();
    CHECK(transition_near(fill(), transition_black.mix(transition_white, 0.5f)));
    aqr::advance_animations(transition_t0 + 300ms);
    aqr::flush_updates();
    CHECK(fill() == transition_black);
}

TEST_CASE("transition.hover_without_motion_changes_at_once") {
    const auto button = aqr::button("Go").style([] { return aqr::button_style{.background = transition_black, .hover_background = transition_white}; });
    aqr::glyph_atlas atlas;
    const auto shown = aqr::window(button);
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, {400, 300}, first);
    aqr::detail::mouse_dispatcher input;
    const auto bounds = node_of(button)->bounds();
    mouse(input, shown.content(), aqr::mouse_event_type::move, {bounds.x + 2, bounds.y + 2});
    expect_background(button, atlas, transition_white);
    CHECK(!aqr::animations_running());
}
