#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

import aqr.widgets;
import aqr.controls;
import std;
import aqr.gfx;

#include "widgets_helpers.hpp"

TEST_CASE("widgets.slider_mouse_values") {
    const int initial = 4;
    int value = 4;
    std::vector<int> changes;
    aqr::slider slider = aqr::slider(initial, -10, 10)
                             .on_change([&](int next) {
                                 CHECK(initial == 4);
                                 value = next;
                                 changes.push_back(next);
                             })
                             .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;

    mouse(input, slider, aqr::mouse_event_type::move, {90, 52});
    input.dispatch(slider, {.type = aqr::mouse_event_type::scroll, .position = {90, 52}, .scroll = {0, 10}});
    mouse(input, slider, aqr::mouse_event_type::release, {90, 52}, aqr::mouse_button::left);
    click_at(input, slider, {90, 52}, aqr::mouse_button::right);
    click_at(input, slider, {90, 52}, aqr::mouse_button::middle);
    CHECK(value == 4);
    CHECK(changes.empty());

    const std::array positions{
        std::pair{31.0f, -10},
        std::pair{149.0f, 10},
        std::pair{40.0f, -10},
        std::pair{140.0f, 10},
        std::pair{90.0f, 0},
        std::pair{102.5f, 3},
        std::pair{77.5f, -3},
    };

    for (const auto& [x, expected] : positions) {
        mouse(input, slider, aqr::mouse_event_type::press, {x, 52}, aqr::mouse_button::left);
        CHECK(value == expected);
        mouse(input, slider, aqr::mouse_event_type::release, {x, 52}, aqr::mouse_button::left);
        CHECK(value == expected);
    }

    CHECK(changes == std::vector<int>{-10, 10, -10, 10, 0, 3, -3});
}

TEST_CASE("widgets.slider_dynamic_range") {
    aqr::signal value = 5;
    aqr::signal max = 10;
    aqr::signal steps = std::size_t{0};
    std::vector<int> changes;
    aqr::slider slider = aqr::slider(value, 0, max)
                             .steps(steps)
                             .on_change([&](int next) { changes.push_back(next); })
                             .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({0, 0, 120, 24});
    CHECK(slider.describe() == "slider(5, 0..10)");

    max.set(20);
    aqr::flush_updates();
    CHECK(slider.describe() == "slider(5, 0..20)");
    CHECK(value() == 5);
    CHECK(changes.empty());
    max.set(4);
    aqr::flush_updates();
    CHECK(slider.describe() == "slider(5, 0..4)");
    CHECK(value() == 5);

    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {60, 12});
    CHECK(value() == 2);
    CHECK(changes == std::vector{2});

    max.set(10);
    steps.set(2);
    aqr::flush_updates();
    click_at(input, slider, {40, 12});
    CHECK(value() == 5);
    CHECK(changes == std::vector{2, 5});
}

template <class Value>
void test_slider_numeric_type() {
    Value value = 0;
    std::vector<Value> changes;
    auto slider = aqr::slider(Value{0}, 0, 8)
                      .style(aqr::slider_style{.thumb_radius = 10})
                      .on_change([&](auto next) {
                          static_assert(std::same_as<decltype(next), Value>);
                          value = next;
                          changes.push_back(next);
                      });
    static_assert(std::same_as<decltype(slider), aqr::slider<Value>>);
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;

    click_at(input, slider, {40, 52});
    CHECK(value == 0);
    CHECK(changes.empty());
    mouse(input, slider, aqr::mouse_event_type::press, {71.25f, 52}, aqr::mouse_button::left);

    if constexpr (std::integral<Value>) {
        CHECK(value == 3);
    } else {
        CHECK(value == Value{2.5});
    }

    mouse(input, slider, aqr::mouse_event_type::move, {90, 200});
    CHECK(value == 4);
    mouse(input, slider, aqr::mouse_event_type::release, {250, 200}, aqr::mouse_button::left);
    CHECK(value == 8);
    CHECK(changes.size() == 3);
    mouse(input, slider, aqr::mouse_event_type::move, {40, 52});
    CHECK(value == 8);
    CHECK(changes.size() == 3);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    slider.paint(frame);
    CHECK(frame.instances().size() == 3);

    if (frame.instances().size() == 3) {
        CHECK(frame.instances().back().rect[0] == 130);
    }

    CHECK(slider.describe() == "slider(8, 0..8)");
}

TEST_CASE("widgets.slider_numeric_types") {
    test_slider_numeric_type<char>();
    test_slider_numeric_type<signed char>();
    test_slider_numeric_type<unsigned char>();
    test_slider_numeric_type<wchar_t>();
    test_slider_numeric_type<char8_t>();
    test_slider_numeric_type<char16_t>();
    test_slider_numeric_type<char32_t>();
    test_slider_numeric_type<short>();
    test_slider_numeric_type<unsigned short>();
    test_slider_numeric_type<int>();
    test_slider_numeric_type<unsigned int>();
    test_slider_numeric_type<long>();
    test_slider_numeric_type<unsigned long>();
    test_slider_numeric_type<long long>();
    test_slider_numeric_type<unsigned long long>();
    test_slider_numeric_type<float>();
    test_slider_numeric_type<double>();
    test_slider_numeric_type<long double>();
}

TEST_CASE("widgets.slider_boolean_type") {
    bool value = false;
    bool notified = false;
    auto slider = aqr::slider(value, false, true)
                      .on_change([&](bool next) { notified = next; })
                      .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {140, 52});
    CHECK(!value);
    CHECK(notified);
    CHECK(slider.describe() == "slider(1, 0..1)");
}

TEMPLATE_TEST_CASE("widgets.slider_owned_state", "", int, double) {
    using Value = TestType;

    const Value initial = 5;
    auto from_constant = aqr::slider(initial, 0, 10);
    static_assert(std::same_as<decltype(from_constant), aqr::slider<Value>>);
    CHECK(from_constant.describe() == "slider(5, 0..10)");

    Value source = 3;
    auto independent = aqr::slider(source, 0, 10).style(aqr::slider_style{.thumb_radius = 10});
    source = 9;
    CHECK(independent.describe() == "slider(3, 0..10)");
    independent.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, independent, {140, 52});
    CHECK(source == 9);
    CHECK(independent.describe() == "slider(10, 0..10)");

    aqr::element retained;
    {
        Value local = 5;
        retained = aqr::slider(local, 0, 10).style(aqr::slider_style{.thumb_radius = 10});
    }
    CHECK(retained.describe() == "slider(5, 0..10)");
    retained.arrange({30, 40, 120, 24});
    click_at(input, retained, {40, 52});
    CHECK(retained.describe() == "slider(0, 0..10)");
    const aqr::element copy = retained;
    click_at(input, copy, {140, 52});
    CHECK(retained.describe() == "slider(10, 0..10)");
    CHECK(copy.describe() == retained.describe());
}

TEST_CASE("widgets.slider_binding") {
    aqr::signal level = 2;
    std::vector<int> changes;
    auto slider = aqr::slider(aqr::binding([level] { return level(); }, [level](int next) { level.set(std::min(next, 6)); }), 0, 10)
                      .style(aqr::slider_style{.thumb_radius = 10})
                      .on_change([&](int next) { changes.push_back(next); });
    static_assert(std::same_as<decltype(slider), aqr::slider<int>>);
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {140, 52});
    CHECK(level() == 6);
    CHECK(slider.describe() == "slider(6, 0..10)");
    CHECK(changes == std::vector{6});
}

TEMPLATE_TEST_CASE("widgets.slider_signal_binding", "", int, double) {
    using Value = TestType;

    aqr::signal<Value> level = 5;
    std::vector<Value> changes;
    auto slider = aqr::slider(level, 0, 10)
                      .style(aqr::slider_style{.thumb_radius = 10})
                      .on_change([&](Value next) {
                          CHECK(level() == next);
                          changes.push_back(next);
                      });
    static_assert(std::same_as<decltype(slider), aqr::slider<Value>>);
    const auto mirror = aqr::slider(level, 0, 10);
    CHECK(slider.describe() == "slider(5, 0..10)");
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;

    click_at(input, slider, {140, 52});
    CHECK(level() == 10);
    CHECK(changes == std::vector<Value>{10});
    aqr::flush_updates();
    CHECK(mirror.describe() == "slider(10, 0..10)");

    level.set(2);
    aqr::flush_updates();
    CHECK(slider.describe() == "slider(2, 0..10)");
    CHECK(mirror.describe() == "slider(2, 0..10)");
    CHECK(changes.size() == 1);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    slider.paint(frame);
    CHECK(frame.instances().size() == 3);

    if (frame.instances().size() == 3) {
        CHECK(frame.instances().back().rect[0] == 50);
    }

    click_at(input, slider, {40, 52});
    CHECK(level() == 0);
    CHECK(changes == std::vector<Value>{10, 0});
}

TEMPLATE_TEST_CASE("widgets.slider_numeric_limits", "", long long, unsigned long long, float, double, long double) {
    using Value = TestType;

    constexpr Value min = std::numeric_limits<Value>::lowest();
    constexpr Value max = std::numeric_limits<Value>::max();
    Value value = 0;
    auto slider = aqr::slider(Value{0}, min, max)
                      .on_change([&](Value next) { value = next; })
                      .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {140, 52});
    CHECK(value == max);
    click_at(input, slider, {40, 52});
    CHECK(value == min);
    click_at(input, slider, {90, 52});
    CHECK(value > min);
    CHECK(value < max);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    slider.paint(frame);
    CHECK(frame.instances().size() == 3);

    if (frame.instances().size() == 3) {
        CHECK(frame.instances().back().rect[0] == 80);
    }
}

TEST_CASE("widgets.slider_callback_replacement") {
    int value = 0;
    std::vector<int> changes;
    auto slider = aqr::slider(value, 0, 10).style(aqr::slider_style{.thumb_radius = 10});
    const auto copy = slider;
    slider.on_change([&, count = 0](int next) mutable {
        changes.push_back(++count);

        if (next == 10) {
            copy.on_change({});
        }
    });
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, copy, {90, 52});
    CHECK(slider.describe() == "slider(5, 0..10)");
    click_at(input, slider, {140, 52});
    click_at(input, slider, {40, 52});
    CHECK(value == 0);
    CHECK(changes == std::vector<int>{1, 2});

    slider.on_change([&](int) {
        slider.on_change([&](int next) { changes.push_back(next); });
    });
    click_at(input, slider, {90, 52});
    click_at(input, slider, {140, 52});
    CHECK(changes == std::vector<int>{1, 2, 10});
}

TEST_CASE("widgets.slider_callback_lifetime") {
    auto value = std::make_shared<int>(0);
    const std::weak_ptr<int> value_lifetime = value;
    aqr::element root;
    int calls = 0;
    root = aqr::slider(*value, 0, 10)
               .on_change([&](int next) {
                   ++calls;
                   CHECK(next == 5);
                   CHECK(*value == 0);
                   root = {};
                   value.reset();
               })
               .style(aqr::slider_style{.thumb_radius = 10});
    root.arrange({30, 40, 120, 24});
    const std::weak_ptr<aqr::detail::node> node_lifetime = root.hit_test({90, 52});
    aqr::detail::mouse_dispatcher input;
    click_at(input, root, {90, 52});
    CHECK(calls == 1);
    CHECK(root.describe() == "empty");
    CHECK(value_lifetime.expired());
    CHECK(node_lifetime.expired());
}

TEST_CASE("widgets.slider_mouse_drag") {
    int value = 5;
    aqr::slider slider = aqr::slider(5, 0, 10)
                             .on_change([&](int next) { value = next; })
                             .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;

    mouse(input, slider, aqr::mouse_event_type::press, {90, 52}, aqr::mouse_button::left);
    CHECK(value == 5);
    mouse(input, slider, aqr::mouse_event_type::move, {-100, -100});
    CHECK(value == 0);
    mouse(input, slider, aqr::mouse_event_type::move, {250, 200});
    CHECK(value == 10);
    mouse(input, slider, aqr::mouse_event_type::move, {115, 200});
    CHECK(value == 8);

    mouse(input, slider, aqr::mouse_event_type::release, {40, 52}, aqr::mouse_button::right);
    mouse(input, slider, aqr::mouse_event_type::press, {140, 52}, aqr::mouse_button::right);
    mouse(input, slider, aqr::mouse_event_type::release, {40, 52}, aqr::mouse_button::middle);
    CHECK(value == 8);
    mouse(input, slider, aqr::mouse_event_type::move, {90, 52});
    CHECK(value == 5);
    mouse(input, slider, aqr::mouse_event_type::release, {140, 52}, aqr::mouse_button::left);
    CHECK(value == 10);
    mouse(input, slider, aqr::mouse_event_type::move, {40, 52});
    mouse(input, slider, aqr::mouse_event_type::release, {40, 52}, aqr::mouse_button::left);
    CHECK(value == 10);

    mouse(input, slider, aqr::mouse_event_type::press, {20, 52}, aqr::mouse_button::left);
    mouse(input, slider, aqr::mouse_event_type::move, {40, 52});
    mouse(input, slider, aqr::mouse_event_type::release, {40, 52}, aqr::mouse_button::left);
    CHECK(value == 10);
}

TEST_CASE("widgets.slider_mouse_cancel") {
    int value = 5;
    aqr::slider slider = aqr::slider(5, 0, 10)
                             .on_change([&](int next) { value = next; })
                             .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;

    for (const auto type : {aqr::mouse_event_type::leave, aqr::mouse_event_type::cancel}) {
        mouse(input, slider, aqr::mouse_event_type::press, {40, 52}, aqr::mouse_button::left);
        mouse(input, slider, aqr::mouse_event_type::move, {90, 52});
        CHECK(value == 5);
        mouse(input, slider, type, {115, 52});
        mouse(input, slider, aqr::mouse_event_type::move, {140, 52});
        mouse(input, slider, aqr::mouse_event_type::release, {140, 52}, aqr::mouse_button::left);
        CHECK(value == 5);
    }
}

TEST_CASE("widgets.slider_mouse_ranges") {
    for (const auto& [min, max] : {std::pair{5, 5}, std::pair{10, 0}}) {
        int value = 42;
        aqr::slider slider = aqr::slider(value, min, max).style(aqr::slider_style{.thumb_radius = 10});
        slider.arrange({30, 40, 120, 24});
        aqr::detail::mouse_dispatcher input;
        input.dispatch(slider, {.type = aqr::mouse_event_type::press, .position = {90, 52}, .button = aqr::mouse_button::left});
        mouse(input, slider, aqr::mouse_event_type::move, {140, 52});
        mouse(input, slider, aqr::mouse_event_type::release, {140, 52}, aqr::mouse_button::left);
        CHECK(value == 42);
        CHECK(slider.describe() == std::format("slider(42, {}..{})", min, max));
    }

    for (const float width : {10.0f, 20.0f}) {
        int value = 5;
        aqr::slider slider = aqr::slider(value, 0, 10).style(aqr::slider_style{.thumb_radius = 10});
        slider.arrange({30, 40, width, 24});
        aqr::detail::mouse_dispatcher input;
        input.dispatch(slider, {.type = aqr::mouse_event_type::press, .position = {35, 52}, .button = aqr::mouse_button::left});
        mouse(input, slider, aqr::mouse_event_type::move, {140, 52});
        mouse(input, slider, aqr::mouse_event_type::release, {140, 52}, aqr::mouse_button::left);
        CHECK(value == 5);
        CHECK(slider.describe() == "slider(5, 0..10)");
    }

    constexpr int min = std::numeric_limits<int>::min();
    constexpr int max = std::numeric_limits<int>::max();
    int value = 0;
    aqr::slider slider = aqr::slider(0, min, max)
                             .on_change([&](int next) { value = next; })
                             .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    const std::array positions{
        std::pair{40.0f, min},
        std::pair{65.0f, -1073741824},
        std::pair{115.0f, 1073741823},
        std::pair{140.0f, max},
    };

    for (const auto& [x, expected] : positions) {
        click_at(input, slider, {x, 52});
        CHECK(value == expected);
    }

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    slider.paint(frame);
    CHECK(frame.instances().size() == 3);

    if (frame.instances().size() == 3) {
        CHECK(frame.instances().back().rect[0] == 130);
    }
}

TEST_CASE("widgets.slider_mouse_repaint") {
    int value = 0;
    aqr::slider slider = aqr::slider(0, 0, 10)
                             .on_change([&](int next) { value = next; })
                             .style(aqr::slider_style{.thumb_radius = 10});
    const aqr::window shown = aqr::window(slider).size(aqr::size{180, 104}).style(aqr::window_style{.padding = {30, 40, 30, 40}});
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 2);
    aqr::paint_window(shown, shown.size(), first);
    const auto updates = aqr::detail::element_access::updates(slider);
    aqr::detail::mouse_dispatcher input;
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);

    mouse(input, slider, aqr::mouse_event_type::press, {90, 52}, aqr::mouse_button::left);
    CHECK(value == 5);
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    aqr::canvas changed(atlas, 2);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    CHECK(changed.instances().size() == 3);

    if (changed.instances().size() == 3) {
        CHECK(changed.instances().back().rect[0] == 160);
        CHECK(changed.instances().back().rect[2] == 40);
    }

    CHECK(!input.dispatch(slider, {.type = aqr::mouse_event_type::move, .position = {91, 52}}));
    mouse(input, slider, aqr::mouse_event_type::release, {90, 52}, aqr::mouse_button::left);
    mouse(input, slider, aqr::mouse_event_type::press, {90, 52}, aqr::mouse_button::left);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    mouse(input, slider, aqr::mouse_event_type::move, {140, 52});
    CHECK(value == 10);
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
}

template <class Value>
concept has_slider_steps = requires(const aqr::slider<Value>& control) {
    { control.steps(4) } -> std::same_as<aqr::slider<Value>>;
    { control.steps(0) } -> std::same_as<aqr::slider<Value>>;
};

TEMPLATE_TEST_CASE("widgets.slider_steps", "", int, float, double, long double) {
    using Value = TestType;

    static_assert(has_slider_steps<int>);
    static_assert(has_slider_steps<unsigned long long>);
    static_assert(has_slider_steps<bool>);
    static_assert(has_slider_steps<float>);
    static_assert(has_slider_steps<double>);
    static_assert(has_slider_steps<long double>);

    int changes = 0;
    const auto stop_indicator_color = aqr::rgb(0x123456);
    const auto filled_stop_indicator_color = aqr::rgb(0xabcdef);
    auto slider = aqr::slider(Value{0}, -2, 2)
                      .on_change([&](Value next) {
                          CHECK(next == 1);
                          ++changes;
                      })
                      .style(aqr::slider_style{.thumb_radius = 10, .stop_indicator_radius = 1, .stop_indicator = stop_indicator_color, .filled_stop_indicator = filled_stop_indicator_color});
    const auto copy = slider;
    const aqr::window shown = aqr::window(slider).size(aqr::size{180, 104}).style(aqr::window_style{.padding = {30, 40, 30, 40}});
    aqr::glyph_atlas atlas;
    aqr::canvas plain(atlas, 1);
    aqr::paint_window(shown, shown.size(), plain);
    CHECK(plain.instances().size() == 3);
    const auto updates = aqr::detail::element_access::updates(slider);
    copy.steps(4);
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);

    aqr::canvas marked(atlas, 1);
    aqr::paint_window(shown, shown.size(), marked);
    CHECK(marked.instances().size() == 8);

    if (marked.instances().size() == 8) {
        for (const auto& [index, mark] : std::views::enumerate(marked.instances().subspan(2, 5))) {
            CHECK(mark.rect[0] == 39 + index * 25);
            CHECK(mark.rect[1] == 51);
            CHECK(mark.rect[2] == 2);
            CHECK(mark.rect[3] == 2);
            CHECK(mark.shape[0] == 1);
            CHECK(mark.shape[2] == aqr::detail::kind_segment);
            CHECK(mark.data[0] == mark.data[2]);
            CHECK(mark.data[1] == mark.data[3]);
            const auto expected = index <= 2 ? filled_stop_indicator_color : stop_indicator_color;
            CHECK(mark.color[0] == expected.r);
            CHECK(mark.color[1] == expected.g);
            CHECK(mark.color[2] == expected.b);
        }

        CHECK(marked.instances().back().rect[0] == 80);
    }

    copy.steps(4);
    CHECK(!updates->needs_paint);
    CHECK(!updates->needs_layout);
    CHECK(changes == 0);
    CHECK(slider.describe() == "slider(0, -2..2)");
    slider.steps(0);
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);
    aqr::canvas hidden(atlas, 1);
    aqr::paint_window(shown, shown.size(), hidden);
    CHECK(hidden.instances().size() == 3);

    slider.steps(4);
    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {115, 52});
    CHECK(changes == 1);
    CHECK(slider.describe() == "slider(1, -2..2)");
    aqr::canvas changed(atlas, 2);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(changed.instances().size() == 8);

    if (changed.instances().size() == 8) {
        const auto& active = changed.instances()[5];
        const auto& inactive = changed.instances()[6];
        CHECK(active.color[0] == filled_stop_indicator_color.r);
        CHECK(inactive.color[0] == stop_indicator_color.r);
        CHECK(active.rect[2] == 4);
        CHECK(active.rect[3] == 4);
        CHECK(active.shape[0] == 2);
    }
}

TEMPLATE_TEST_CASE("widgets.slider_step_values", "", int, unsigned long long, float, double, long double) {
    using Value = TestType;

    Value value = 0;
    int changes = 0;
    auto slider = aqr::slider(Value{0}, 0, 8)
                      .steps(4)
                      .on_change([&](Value next) {
                          value = next;
                          ++changes;
                      })
                      .style(aqr::slider_style{.thumb_radius = 10});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {58, 52});
    CHECK(value == 2);
    CHECK(changes == 1);
    click_at(input, slider, {68, 52});
    CHECK(value == 2);
    CHECK(changes == 1);
    mouse(input, slider, aqr::mouse_event_type::press, {78, 52}, aqr::mouse_button::left);
    CHECK(value == 4);
    CHECK(changes == 2);
    mouse(input, slider, aqr::mouse_event_type::move, {128, 52});
    CHECK(value == 8);
    CHECK(changes == 3);
    mouse(input, slider, aqr::mouse_event_type::release, {28, 52}, aqr::mouse_button::left);
    CHECK(value == 0);
    CHECK(changes == 4);

    slider.steps(1);
    click_at(input, slider, {89, 52});
    CHECK(value == 0);
    CHECK(changes == 4);
    click_at(input, slider, {90, 52});
    CHECK(value == 8);
    CHECK(changes == 5);

    slider.steps(0);
    click_at(input, slider, {71.25f, 52});

    if constexpr (std::integral<Value>) {
        CHECK(value == 3);
    } else {
        CHECK(value == Value{2.5});
    }

    CHECK(changes == 6);
}

TEST_CASE("widgets.slider_fractional_steps") {
    double value = 0;
    auto slider = aqr::slider(0.0, -0.5, 0.5)
                      .steps(4)
                      .on_change([&](double next) { value = next; })
                      .style(aqr::slider_style{.thumb_radius = 10, .stop_indicator_radius = 1});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;

    for (const auto& [x, expected] : {std::pair{40.0f, -0.5}, {58.0f, -0.25}, {90.0f, 0.0}, {123.0f, 0.25}, {140.0f, 0.5}}) {
        click_at(input, slider, {x, 52});
        CHECK(value == expected);
    }

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    slider.paint(frame);
    CHECK(frame.instances().size() == 8);

    if (frame.instances().size() == 8) {
        for (const auto& [index, mark] : std::views::enumerate(frame.instances().subspan(2, 5))) {
            CHECK(mark.rect[0] == 39 + index * 25);
        }
    }
}

TEST_CASE("widgets.slider_rounded_steps") {
    int value = 0;
    auto slider = aqr::slider(0, 0, 5)
                      .steps(2)
                      .on_change([&](int next) { value = next; })
                      .style(aqr::slider_style{.thumb_radius = 10, .stop_indicator_radius = 1});
    slider.arrange({30, 40, 120, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {90, 52});
    CHECK(value == 3);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    slider.paint(frame);
    CHECK(frame.instances().size() == 6);

    if (frame.instances().size() == 6) {
        CHECK(std::abs(frame.instances()[3].rect[0] - 99) < 0.001f);
        CHECK(std::abs(frame.instances().back().rect[0] - 90) < 0.001f);
    }

    slider.steps(100);
    click_at(input, slider, {80, 52});
    CHECK(value == 2);
    aqr::canvas dense(atlas, 1);
    slider.paint(dense);
    CHECK(dense.instances().size() == 9);
}

TEMPLATE_TEST_CASE("widgets.slider_step_limits", "", long long, unsigned long long, bool, float, double, long double) {
    using Value = TestType;

    auto slider = aqr::slider(Value{0}, std::numeric_limits<Value>::lowest(), std::numeric_limits<Value>::max())
                      .steps(std::numeric_limits<std::size_t>::max())
                      .style(aqr::slider_style{.thumb_radius = 10, .stop_indicator_radius = 1});
    slider.arrange({30, 40, 120, 24});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    slider.paint(frame);
    CHECK(frame.instances().size() >= 5);
    CHECK(frame.instances().size() <= 29);

    if (frame.instances().size() < 5) {
        return;
    }

    const auto marks = frame.instances().subspan(2, frame.instances().size() - 3);
    CHECK(marks.front().rect[0] == 39);
    CHECK(marks.back().rect[0] == 139);

    for (const auto& [previous, mark] : marks | std::views::pairwise) {
        CHECK(mark.rect[0] >= previous.rect[0] + 2);
    }

    Value value = 0;
    slider.steps(4).on_change([&](Value next) { value = next; });
    aqr::detail::mouse_dispatcher input;
    click_at(input, slider, {140, 52});
    CHECK(value == std::numeric_limits<Value>::max());
    click_at(input, slider, {40, 52});
    CHECK(value == std::numeric_limits<Value>::lowest());
    click_at(input, slider, {90, 52});

    if constexpr (!std::same_as<Value, bool>) {
        CHECK(value > std::numeric_limits<Value>::lowest());
        CHECK(value < std::numeric_limits<Value>::max());
    }

    aqr::canvas stepped(atlas, 1);
    slider.paint(stepped);
    CHECK(stepped.instances().size() >= 5);
    CHECK(stepped.instances().size() <= 8);

    for (const auto& instance : stepped.instances()) {
        for (const float coordinate : instance.rect) {
            CHECK(std::isfinite(coordinate));
        }
    }
}

TEST_CASE("widgets.slider_step_invalid_ranges") {
    aqr::glyph_atlas atlas;

    for (const auto& [min, max] : {std::pair{5, 5}, std::pair{10, 0}}) {
        auto slider = aqr::slider(5, min, max).steps(10);
        slider.arrange({30, 40, 120, 24});
        aqr::canvas frame(atlas, 1);
        slider.paint(frame);
        CHECK(frame.instances().size() == 3);
    }

    for (const float width : {10.0f, 20.0f}) {
        auto slider = aqr::slider(0, 0, 10).steps(10).style(aqr::slider_style{.thumb_radius = 10});
        slider.arrange({30, 40, width, 24});
        aqr::canvas frame(atlas, 1);
        slider.paint(frame);
        CHECK(frame.instances().size() == 3);
    }
}
