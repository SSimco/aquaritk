#include <catch2/catch_test_macros.hpp>

#include <stdlib.h>
#include <time.h>

#include "harness/harness.hpp"

import aqr.core;
import std;

TEST_CASE("core.signal_effect_updates") {
    aqr::signal count = 0;
    int runs = 0;
    aqr::effect tracked([&] { count(); ++runs; });
    CHECK(runs == 1);

    count += 1;
    CHECK(runs == 1);
    aqr::flush_updates();
    CHECK(runs == 2);

    count += 1;
    count += 1;
    aqr::flush_updates();
    CHECK(runs == 3);

    count.set(3);
    aqr::flush_updates();
    CHECK(runs == 3);
}

template <class Source>
concept has_signal_setter = requires(const Source& source) { source.set(1); };

template <class Source>
concept has_signal_updater = requires(const Source& source, std::function<void(int&)> update) { source.update(update); };

TEST_CASE("core.read_only_signal") {
    aqr::signal source = 1;
    aqr::read_only_signal view(source);
    const auto copy = view;
    STATIC_REQUIRE((std::same_as<decltype(view), aqr::read_only_signal<int>>));
    STATIC_REQUIRE((std::same_as<decltype(view()), int>));
    STATIC_REQUIRE_FALSE(has_signal_setter<decltype(view)>);
    STATIC_REQUIRE_FALSE(has_signal_updater<decltype(view)>);
    STATIC_REQUIRE_FALSE((std::convertible_to<decltype(view), aqr::signal<int>>));
    STATIC_REQUIRE((std::constructible_from<decltype(view), std::function<int()>>));
    STATIC_REQUIRE((std::constructible_from<decltype(view), std::function<int&()>>));
    STATIC_REQUIRE_FALSE((std::constructible_from<decltype(view), std::function<std::string()>>));

    int seen = 0;
    int calls = 0;
    aqr::effect tracked([&] { seen = copy(); ++calls; });
    CHECK(seen == 1);
    CHECK(calls == 1);
    source.set(2);
    CHECK(view() == 2);
    aqr::flush_updates();
    CHECK(seen == 2);
    CHECK(calls == 2);
}

TEST_CASE("core.read_only_computed") {
    aqr::signal source = 3;
    aqr::read_only_signal view(aqr::computed([source] { return source() * 2; }));
    int seen = 0;
    aqr::effect tracked([&] { seen = view(); });
    CHECK(seen == 6);
    source.set(4);
    aqr::flush_updates();
    CHECK(seen == 8);
}

TEST_CASE("core.read_only_signal_lifetime") {
    std::weak_ptr<int> lifetime;
    std::optional<aqr::read_only_signal<int>> view;
    {
        auto value = std::make_shared<int>(7);
        lifetime = value;
        view.emplace([value]() -> const int& { return *value; });
    }
    {
        const auto copy = *view;
        view.reset();
        CHECK(!lifetime.expired());
        CHECK(copy() == 7);
    }
    CHECK(lifetime.expired());

    aqr::read_only_signal owned([value = std::make_unique<int>(9)]() -> const int& { return *value; });
    CHECK(owned() == 9);
}

TEST_CASE("core.effect_dependency_changes") {
    aqr::signal use_a = true;
    aqr::signal a = 1;
    aqr::signal b = 2;
    int runs = 0;
    aqr::effect tracked([&] { use_a() ? a() : b(); ++runs; });

    b += 1;
    aqr::flush_updates();
    CHECK(runs == 1);

    use_a.set(false);
    aqr::flush_updates();
    CHECK(runs == 2);

    a += 1;
    aqr::flush_updates();
    CHECK(runs == 2);

    b += 1;
    aqr::flush_updates();
    CHECK(runs == 3);
}

TEST_CASE("core.signal_update") {
    aqr::signal items = std::vector{1};
    std::size_t seen = 0;
    aqr::effect tracked([&] { seen = items().size(); });

    items.update([](auto& values) { values.push_back(2); });
    aqr::flush_updates();
    CHECK(seen == 2);
}

TEST_CASE("core.queued_effect_destruction") {
    aqr::signal count = 0;
    int runs = 0;
    {
        aqr::effect tracked([&] { count(); ++runs; });
        count += 1;
    }
    aqr::flush_updates();
    CHECK(runs == 1);
}

TEST_CASE("core.signal_capture_lifetime") {
    int runs = 0;
    auto tracked = [&] {
        aqr::signal count = 0;
        return std::make_unique<aqr::effect>([=, &runs] { count(); ++runs; });
    }();
    aqr::flush_updates();
    CHECK(runs == 1);
}

TEST_CASE("core.untracked_dependencies") {
    aqr::signal source = 1;
    aqr::signal ignored = 2;
    int runs = 0;
    int seen = 0;
    aqr::effect tracked([&] {
        seen = aqr::untracked([&] { return ignored(); });
        source();
        ++runs;
    });
    CHECK(runs == 1);
    CHECK(seen == 2);

    ignored.set(3);
    aqr::flush_updates();
    CHECK(runs == 1);

    source.set(2);
    aqr::flush_updates();
    CHECK(runs == 2);
    CHECK(seen == 3);
}

TEST_CASE("core.untracked_nested_effect") {
    aqr::signal outer_source = 0;
    aqr::signal inner_source = 0;
    int outer_runs = 0;
    int inner_runs = 0;
    std::unique_ptr<aqr::effect> inner;
    aqr::effect outer([&] {
        aqr::untracked([&] {
            inner = std::make_unique<aqr::effect>([&] {
                inner_source();
                ++inner_runs;
            });
        });
        outer_source();
        ++outer_runs;
    });

    inner_source.set(1);
    aqr::flush_updates();
    CHECK(outer_runs == 1);
    CHECK(inner_runs == 2);

    outer_source.set(1);
    aqr::flush_updates();
    CHECK(outer_runs == 2);
    CHECK(inner_runs == 3);
}

TEST_CASE("core.untracked_reference_result") {
    int value = 4;
    int& result = aqr::untracked([&]() -> int& { return value; });
    CHECK(&result == &value);
    result = 5;
    CHECK(value == 5);
}

TEST_CASE("core.untracked_move_only_result") {
    const auto owned = aqr::untracked([source = std::make_unique<int>(6)]() mutable {
        return std::move(source);
    });
    CHECK(*owned == 6);
}

TEST_CASE("core.untracked_restores_tracking") {
    aqr::signal source = 0;
    aqr::signal ignored = 0;
    int runs = 0;
    aqr::effect tracked([&] {
        aqr::untracked(ignored);
        source();
        ++runs;
    });

    ignored.set(1);
    aqr::flush_updates();
    CHECK(runs == 1);

    source.set(1);
    aqr::flush_updates();
    CHECK(runs == 2);

    CHECK_ABORTS(aqr::untracked([] { throw std::runtime_error("Untracked callback"); }));
}

template <class Source>
concept writable = requires(const Source& source) { source.set(true); };

TEST_CASE("core.computed_follows_sources") {
    enum class mode { view,
                      edit,
                      review };
    aqr::signal current = mode::view;
    int computations = 0;
    const auto editing = aqr::computed([=, &computations] {
        ++computations;
        return current() == mode::edit;
    });
    CHECK(!editing());
    CHECK(computations == 1);

    int runs = 0;
    aqr::effect reader([&] {
        editing();
        ++runs;
    });
    current.set(mode::edit);
    aqr::flush_updates();
    CHECK(editing());
    CHECK(runs == 2);
    CHECK(computations == 2);

    current.set(mode::review);
    aqr::flush_updates();
    CHECK(!editing());
    CHECK(runs == 3);
    current.set(mode::view);
    aqr::flush_updates();
    CHECK(!editing());
    CHECK(runs == 3);
    CHECK(computations == 4);

    static_assert(writable<aqr::signal<bool>> && !writable<aqr::computed<bool>>);
    static_assert(!std::convertible_to<aqr::computed<bool>, aqr::signal<bool>>);
    static_assert(!std::convertible_to<aqr::computed<bool>, aqr::binding<bool>>);

    std::optional<aqr::computed<int>> doubled;
    {
        const auto count = aqr::computed([=] { return current() == mode::edit ? 1 : 0; });
        doubled = aqr::computed([count] { return count() * 2; });
    }
    current.set(mode::edit);
    aqr::flush_updates();
    CHECK((*doubled)() == 2);
}

TEST_CASE("core.computed_lifetime") {
    aqr::signal source = 1;
    int computations = 0;
    {
        const auto copy = aqr::computed([=, &computations] {
            ++computations;
            return source() + 1;
        });
        CHECK(copy() == 2);
    }
    source.set(2);
    aqr::flush_updates();
    CHECK(computations == 1);

    CHECK_ABORTS(std::ignore = aqr::computed([]() -> int { throw std::runtime_error("Computed callback"); }));
}

TEST_CASE("core.rerun_limit") {
    aqr::signal source = 0;
    const auto clamped = aqr::computed([=] {
        const int value = source();

        if (value > 10) {
            source.set(10);
        }

        return std::min(value, 10);
    });
    source.set(15);
    aqr::flush_updates();
    CHECK(aqr::untracked(source) == 10);
    CHECK(clamped() == 10);

    aqr::signal other = 0;
    int runs = 0;
    aqr::effect counted([&] {
        other();
        ++runs;
    });

    for (int value = 1; value <= 150; ++value) {
        other.set(value);
        aqr::flush_updates();
    }

    CHECK(runs == 151);

    CHECK_ABORTS({ aqr::signal count = 0;
        const auto growing = aqr::computed([=] {
            count.set(count() + 1);
            return count();
        });
        count.set(-1);
        aqr::flush_updates(); });
    CHECK_ABORTS({ aqr::signal a = 0;
        aqr::signal b = 0;
        aqr::effect forward([=] { b.set(a() + 1); });
        aqr::effect back([=] { a.set(b() + 1); });
        aqr::flush_updates(); });
}

TEST_CASE("core.effect_constructor_callback_aborts") {
    CHECK_ABORTS(aqr::effect failed([] { throw std::runtime_error("Initial effect callback"); }));
}

TEST_CASE("core.effect_mutable_callback") {
    aqr::signal source = 0;
    std::vector<int> counts;
    aqr::effect tracked([&, count = 0]() mutable {
        source();
        counts.push_back(++count);
    });
    source.set(1);
    aqr::flush_updates();
    CHECK(counts == std::vector{1, 2});
}

TEST_CASE("core.effect_flush_callback_aborts") {
    aqr::signal source = 0;
    aqr::effect failed([&] {
        if (source() != 0) {
            throw std::runtime_error("Queued effect callback");
        }
    });
    source.set(1);
    CHECK_ABORTS(aqr::flush_updates());
}

TEST_CASE("core.effect_self_destruction") {
    aqr::signal source = 0;
    aqr::signal result = 0;
    int runs = 0;
    std::unique_ptr<aqr::effect> tracked;
    auto token = std::make_shared<int>(0);
    const std::weak_ptr<int> lifetime = token;
    tracked = std::make_unique<aqr::effect>([&, token = std::move(token)] {
        ++runs;

        if (source() == 0) {
            return;
        }

        tracked.reset();
        CHECK(!lifetime.expired());
        result.set(result() + 1);
        ++*token;
        CHECK(*token == 1);
    });

    source.set(1);
    aqr::flush_updates();
    CHECK(!tracked);
    CHECK(lifetime.expired());
    CHECK(runs == 2);
    CHECK(result() == 1);

    source.set(2);
    result.set(2);
    aqr::flush_updates();
    CHECK(runs == 2);
}

TEST_CASE("core.untracked_effect_destruction") {
    aqr::signal source = 0;
    aqr::signal result = 0;
    int runs = 0;
    std::unique_ptr<aqr::effect> tracked;
    tracked = std::make_unique<aqr::effect>([&] {
        ++runs;

        if (source() == 0) {
            return;
        }

        aqr::untracked([&] { tracked.reset(); });
        result.set(result() + 1);
    });

    source.set(1);
    aqr::flush_updates();
    CHECK(!tracked);
    CHECK(runs == 2);
    CHECK(result() == 1);

    source.set(2);
    result.set(2);
    aqr::flush_updates();
    CHECK(runs == 2);
}

TEST_CASE("core.nested_effect_destroys_outer") {
    aqr::signal source = 0;
    aqr::signal result = 0;
    int outer_runs = 0;
    int inner_runs = 0;
    std::unique_ptr<aqr::effect> outer;
    outer = std::make_unique<aqr::effect>([&] {
        ++outer_runs;

        if (source() == 0) {
            return;
        }

        aqr::effect inner([&] {
            ++inner_runs;
            outer.reset();
        });
        result.set(result() + 1);
    });

    source.set(1);
    aqr::flush_updates();
    CHECK(!outer);
    CHECK(outer_runs == 2);
    CHECK(inner_runs == 1);
    CHECK(result() == 1);

    source.set(2);
    result.set(2);
    aqr::flush_updates();
    CHECK(outer_runs == 2);
    CHECK(inner_runs == 1);
}

bool core_near(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

using namespace std::chrono_literals;
const auto t0 = std::chrono::steady_clock::time_point{} + 1h;

TEST_CASE("core.animated_tween") {
    aqr::animated<float> value = 0.f;
    int runs = 0;
    aqr::effect tracked([&] { value(); ++runs; });

    value.animate_to(10, aqr::tween{.duration = 100ms, .curve = aqr::linear});
    CHECK(value() == 0);
    CHECK(value.target() == 10);
    CHECK(value.animating());
    CHECK(aqr::animations_running());

    CHECK(aqr::advance_animations(t0));
    CHECK(value() == 0);
    CHECK(aqr::advance_animations(t0 + 50ms));
    CHECK(core_near(value(), 5));
    aqr::flush_updates();
    CHECK(runs == 2);

    CHECK(!aqr::advance_animations(t0 + 150ms));
    CHECK(value() == 10);
    CHECK(!value.animating());
    CHECK(!aqr::animations_running());
}

TEST_CASE("core.animated_interrupt") {
    aqr::animated<float> value = 0.f;
    value.animate_to(10, aqr::tween{.duration = 100ms, .curve = aqr::linear});
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 50ms);

    value.animate_to(10, aqr::tween{.duration = 1s});
    aqr::advance_animations(t0 + 75ms);
    CHECK(core_near(value(), 7.5f));

    value.animate_to(0, aqr::tween{.duration = 100ms, .curve = aqr::linear});
    aqr::advance_animations(t0 + 80ms);
    CHECK(core_near(value(), 7.5f));
    aqr::advance_animations(t0 + 130ms);
    CHECK(core_near(value(), 3.75f));

    value.set(4);
    CHECK(value() == 4);
    CHECK(value.target() == 4);
    CHECK(!value.animating());
    CHECK(!aqr::advance_animations(t0 + 140ms));
    CHECK(value() == 4);
}

TEST_CASE("core.animated_spring") {
    aqr::animated<float> value = 0.f;
    value.animate_to(1, aqr::spring{.response = 400ms, .damping_ratio = 0.5f});
    aqr::advance_animations(t0);

    bool overshot = false;
    auto now = t0;

    for (int frame = 0; frame < 600 && aqr::advance_animations(now += 16ms);) {
        overshot = overshot || value() > 1;
    }

    CHECK(overshot);
    CHECK(value() == 1);
    CHECK(!value.animating());

    value.set(0);
    value.animate_to(1, aqr::spring{.damping_ratio = 1});
    aqr::advance_animations(now);
    while (aqr::advance_animations(now += 16ms)) {
        CHECK(value() <= 1);
    }
    CHECK(value() == 1);
}

TEST_CASE("core.animated_spring_keeps_velocity") {
    aqr::animated<float> value = 0.f;
    value.animate_to(100, aqr::spring{});
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 50ms);
    const float moving = value();
    CHECK(moving > 0);

    value.animate_to(0, aqr::spring{});
    aqr::advance_animations(t0 + 60ms);
    aqr::advance_animations(t0 + 70ms);
    CHECK(value() > moving);

    value.animate_to(0, aqr::spring{.damping_ratio = 2});
    auto now = t0 + 80ms;
    aqr::advance_animations(now);
    while (aqr::advance_animations(now += 16ms)) {
    }
    CHECK(value() == 0);
}

TEST_CASE("core.animated_types") {
    aqr::animated<aqr::point> position = aqr::point{0, 0};
    aqr::animated<aqr::color> fill = aqr::color{0, 0, 0, 1};
    position.animate_to({10, 20}, aqr::tween{.duration = 100ms, .curve = aqr::linear});
    fill.animate_to({1, 0.5f, 0, 1}, aqr::tween{.duration = 100ms, .curve = aqr::linear});
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 50ms);
    CHECK(core_near(position().x, 5));
    CHECK(core_near(position().y, 10));
    CHECK(core_near(fill().r, 0.5f));
    CHECK(core_near(fill().g, 0.25f));
    CHECK(fill().a == 1);

    fill.animate_to({1, 1, 1, 1}, aqr::spring{.damping_ratio = 0.2f});
    auto now = t0 + 60ms;
    aqr::advance_animations(now);
    while (aqr::advance_animations(now += 16ms)) {
        CHECK(fill().r <= 1);
        CHECK(fill().g <= 1);
    }
    CHECK(position().x == 10);
    CHECK(position().y == 20);
}

TEST_CASE("core.animated_on_done") {
    aqr::animated<float> value = 0.f;
    int done = 0;
    value.animate_to(10, aqr::tween{.duration = 100ms}, [&] { ++done; });
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 50ms);
    CHECK(done == 0);
    value.animate_to(10, aqr::tween{}, [&] { done += 10; });
    aqr::advance_animations(t0 + 100ms);
    CHECK(value() == 10);
    CHECK(done == 11);
    aqr::advance_animations(t0 + 200ms);
    CHECK(done == 11);

    value.animate_to(10, aqr::tween{}, [&] { ++done; });
    CHECK(done == 12);

    value.animate_to(0, aqr::tween{.duration = 100ms}, [&] { ++done; });
    aqr::advance_animations(t0 + 300ms);
    value.animate_to(5, aqr::tween{.duration = 100ms});
    aqr::advance_animations(t0 + 500ms);
    value.animate_to(0, aqr::tween{.duration = 100ms}, [&] { ++done; });
    value.set(3);
    CHECK(!aqr::advance_animations(t0 + 600ms));
    CHECK(done == 12);

    value.animate_to(4, aqr::tween{.duration = 100ms}, [&] {
        ++done;
        value.animate_to(0, aqr::tween{.duration = 100ms}, [&] { ++done; });
    });
    aqr::advance_animations(t0 + 700ms);
    CHECK(aqr::advance_animations(t0 + 800ms));
    CHECK(value() == 4);
    CHECK(done == 13);
    CHECK(value.animating());
    aqr::advance_animations(t0 + 810ms);
    CHECK(!aqr::advance_animations(t0 + 910ms));
    CHECK(value() == 0);
    CHECK(done == 14);
}

TEST_CASE("core.animated_stops_without_handles") {
    {
        aqr::animated<float> value = 0.f;
        value.animate_to(1);
        CHECK(aqr::animations_running());
    }
    CHECK(!aqr::animations_running());
    CHECK(!aqr::advance_animations(t0));
}

TEST_CASE("core.reduced_motion") {
    aqr::animated<float> value = 0.f;
    bool done = false;
    aqr::detail::set_reduced_motion(true);
    value.animate_to(1, aqr::tween{.duration = 1s}, [&] { done = true; });
    CHECK(!aqr::advance_animations(t0));
    CHECK(value() == 1);
    CHECK(done);
    CHECK(!value.animating());
    aqr::detail::set_reduced_motion(false);
    value.animate_to(0, aqr::tween{.duration = 1s});
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 500ms);
    CHECK(value() > 0);
    CHECK(value() < 1);
    aqr::advance_animations(t0 + 1s);
}

TEST_CASE("core.ticker") {
    std::vector<std::chrono::steady_clock::time_point> frames;
    bool keep_going = true;
    const aqr::ticker ticks([&](std::chrono::steady_clock::time_point now) {
        frames.push_back(now);
        return keep_going;
    });
    CHECK(!ticks.running());
    CHECK(!aqr::animations_running());

    ticks.start();
    ticks.start();
    CHECK(ticks.running());
    CHECK(aqr::animations_running());
    CHECK(aqr::advance_animations(t0));
    CHECK(aqr::advance_animations(t0 + 16ms));
    CHECK(frames == std::vector{t0, t0 + 16ms});
    ticks.stop();
    CHECK(!aqr::advance_animations(t0 + 32ms));
    CHECK(frames.size() == 2);

    ticks.start();
    keep_going = false;
    CHECK(!aqr::advance_animations(t0 + 48ms));
    CHECK(frames.size() == 3);
    CHECK(!ticks.running());
    keep_going = true;

    aqr::detail::set_reduced_motion(true);
    ticks.start();
    CHECK(!ticks.running());
    aqr::detail::set_reduced_motion(false);
    ticks.start();
    aqr::detail::set_reduced_motion(true);
    CHECK(!aqr::advance_animations(t0 + 64ms));
    CHECK(frames.size() == 3);
    CHECK(!ticks.running());
    aqr::detail::set_reduced_motion(false);

    {
        const aqr::ticker temporary([](auto) { return true; });
        temporary.start();
        CHECK(aqr::animations_running());
    }
    CHECK(!aqr::animations_running());
}

TEST_CASE("core.cubic_bezier") {
    CHECK(core_near(aqr::linear(0.25f), 0.25f, 1e-5f));
    CHECK(aqr::ease_in_out(0) == 0);
    CHECK(aqr::ease_in_out(1) == 1);
    CHECK(core_near(aqr::ease_in_out(0.5f), 0.5f, 1e-4f));
    CHECK(aqr::ease_in(0.25f) < 0.25f);
    CHECK(aqr::ease_out(0.25f) > 0.25f);
    float previous = 0;

    for (int i = 1; i <= 100; ++i) {
        const float eased = aqr::ease_in_out(static_cast<float>(i) / 100);
        CHECK(eased >= previous);
        previous = eased;
    }
}

TEST_CASE("core.rect_contains") {
    constexpr aqr::rect area{10, 20, 30, 40};
    static_assert(aqr::contains(area, {10, 20}));
    CHECK(aqr::contains(area, {39.5f, 59.5f}));
    CHECK(!aqr::contains(area, {40, 30}));
    CHECK(!aqr::contains(area, {20, 60}));
    CHECK(!aqr::contains(area, {9.9f, 30}));
    CHECK(!aqr::contains(area, {20, 19.9f}));
}

bool core_near(aqr::color a, aqr::color b) {
    return std::abs(a.r - b.r) < 1e-5f && std::abs(a.g - b.g) < 1e-5f && std::abs(a.b - b.b) < 1e-5f && std::abs(a.a - b.a) < 1e-5f;
}

TEST_CASE("core.hsv") {
    CHECK(core_near(aqr::to_rgb({0, 1, 1, 1}), aqr::rgb(0xff0000)));
    CHECK(core_near(aqr::to_rgb({1.0f / 6, 1, 1, 0.5f}), aqr::rgb(0xffff00).with_alpha(0.5f)));
    CHECK(core_near(aqr::to_rgb({2.0f / 3, 0.5f, 0.5f, 1}), {0.25f, 0.25f, 0.5f, 1}));
    CHECK(core_near(aqr::to_rgb({1, 1, 1, 1}), aqr::rgb(0xff0000)));
    CHECK(core_near(aqr::to_rgb({2, 1, 1, 1}), aqr::rgb(0xff0000)));

    for (const aqr::color sample : {aqr::rgb(0x2f6fed), aqr::rgb(0xcf222e), aqr::rgb(0x80ff10), aqr::color{0.1f, 0.9f, 0.4f, 0.3f}}) {
        const auto converted = aqr::to_hsv(sample);
        CHECK(converted.h >= 0);
        CHECK(converted.h < 1);
        CHECK(core_near(aqr::to_rgb(converted), sample));
    }

    const auto magenta = aqr::to_hsv(aqr::rgb(0xff00ff));
    CHECK(std::abs(magenta.h - 5.0f / 6) < 1e-5f);
    CHECK(magenta.s == 1);
    CHECK(magenta.v == 1);

    const aqr::hsv previous{.h = 0.4f, .s = 0.7f, .v = 0.2f, .a = 1};
    const auto gray = aqr::to_hsv({0.5f, 0.5f, 0.5f, 1}, previous);
    CHECK(gray.h == 0.4f);
    CHECK(gray.s == 0);
    CHECK(gray.v == 0.5f);
    const auto black = aqr::to_hsv({0, 0, 0, 0.5f}, previous);
    CHECK(black.h == 0.4f);
    CHECK(black.s == 0.7f);
    CHECK(black.v == 0);
    CHECK(black.a == 0.5f);
}

TEST_CASE("core.hex_colors") {
    CHECK(aqr::to_hex(aqr::rgb(0x2f6fed)) == "#2f6fed");
    CHECK(aqr::to_hex(aqr::rgb(0x2f6fed).with_alpha(0.5f), true) == "#2f6fed80");
    CHECK(aqr::to_hex({2, -1, 0.5f, 1}) == "#ff0080");

    CHECK(aqr::parse_hex("#2F6FED") == aqr::rgb(0x2f6fed));
    CHECK(aqr::parse_hex("2f6fed") == aqr::rgb(0x2f6fed));
    CHECK(aqr::parse_hex("#f80") == aqr::rgb(0xff8800));
    CHECK(aqr::parse_hex("#f808") == aqr::rgb(0xff8800).with_alpha(0x88 / 255.0f));
    CHECK(aqr::parse_hex("#2f6fed00") == aqr::rgb(0x2f6fed).with_alpha(0));

    for (const std::string_view invalid : {"", "#", "#ff", "#fffff", "#ggg", "#2f6fed0", "##fff", "#2f6fed001"}) {
        CHECK(!aqr::parse_hex(invalid));
    }

    CHECK(aqr::to_byte(0.5f) == 128);
    CHECK(aqr::to_byte(-1) == 0);
    CHECK(aqr::to_byte(2) == 255);
}

TEST_CASE("core.animate_follows_source") {
    aqr::signal on = true;
    aqr::animated<float> progress = aqr::animate([=] { return on() ? 1.f : 0.f; }, aqr::tween{.duration = 100ms, .curve = aqr::linear});
    CHECK(progress() == 1);
    CHECK(!progress.animating());

    on.set(false);
    CHECK(!progress.animating());
    aqr::flush_updates();
    CHECK(progress.animating());
    CHECK(progress.target() == 0);
    aqr::advance_animations(t0);
    aqr::advance_animations(t0 + 50ms);
    CHECK(core_near(progress(), 0.5f));
    CHECK(!aqr::advance_animations(t0 + 100ms));
    CHECK(progress() == 0);

    aqr::signal place = aqr::point{1, 2};
    auto follower = aqr::animate(place);
    static_assert(std::same_as<decltype(follower), aqr::animated<aqr::point>>);
    CHECK(follower().x == 1);
    CHECK(follower().y == 2);
}

TEST_CASE("core.animate_stops_with_handles") {
    aqr::signal on = false;
    {
        auto progress = aqr::animate([=] { return on() ? 1.f : 0.f; });
    }
    on.set(true);
    aqr::flush_updates();
    CHECK(!aqr::animations_running());
}

TEST_CASE("core.timers_run_in_deadline_order") {
    const auto start = aqr::detail::timer_clock::now();
    std::vector<int> order;
    aqr::detail::timer late(start + std::chrono::milliseconds(20), [&] { order.push_back(2); });
    aqr::detail::timer early(start + std::chrono::milliseconds(10), [&] { order.push_back(1); });
    CHECK(aqr::detail::next_timer_deadline() == start + std::chrono::milliseconds(10));
    CHECK(!aqr::detail::run_timers(start));
    CHECK(aqr::detail::run_timers(start + std::chrono::milliseconds(30)));
    CHECK((order == std::vector{1, 2}));
    CHECK(!early.active());
    CHECK(!late.active());
    CHECK(!aqr::detail::next_timer_deadline());
}

TEST_CASE("core.timer_cancels_when_destroyed") {
    const auto start = aqr::detail::timer_clock::now();
    int runs = 0;
    {
        aqr::detail::timer dropped(start, [&] { ++runs; });
        CHECK(dropped.active());
    }
    aqr::detail::timer replaced(start, [&] { ++runs; });
    replaced = aqr::detail::timer(start + std::chrono::milliseconds(5), [&] { runs += 10; });
    CHECK(aqr::detail::next_timer_deadline() == start + std::chrono::milliseconds(5));
    aqr::detail::run_timers(start + std::chrono::milliseconds(5));
    CHECK(runs == 10);
}

TEST_CASE("core.timer_restarted_from_callback") {
    const auto start = aqr::detail::timer_clock::now();
    int runs = 0;
    aqr::detail::timer repeating;
    std::function<void()> tick = [&] {
        ++runs;
        repeating = aqr::detail::timer(start, tick);
    };
    repeating = aqr::detail::timer(start, tick);
    aqr::detail::run_timers(start);
    CHECK(runs == 1);
    CHECK(repeating.active());
    aqr::detail::run_timers(start);
    CHECK(runs == 2);
    repeating.cancel();
    CHECK(!aqr::detail::next_timer_deadline());
}

TEST_CASE("core.after_runs_once") {
    const auto start = aqr::detail::timer_clock::now();
    int runs = 0;
    aqr::detail::timer_clock::time_point started;
    aqr::timer once;
    aqr::detail::timer chained(start, [&] {
        started = aqr::detail::timer_now();
        once = aqr::after(std::chrono::milliseconds(50), [&] { ++runs; });
    });
    aqr::detail::run_timers(start);
    CHECK(started == start);
    CHECK(once.running());
    aqr::detail::run_timers(start + std::chrono::milliseconds(49));
    CHECK(runs == 0);
    aqr::detail::run_timers(start + std::chrono::milliseconds(50));
    CHECK(runs == 1);
    CHECK(!once.running());
    aqr::detail::run_timers(start + std::chrono::seconds(10));
    CHECK(runs == 1);

    aqr::timer stopped = aqr::after(std::chrono::milliseconds(1), [&] { ++runs; });
    stopped.stop();
    CHECK(!stopped.running());
    {
        const aqr::timer dropped = aqr::after(std::chrono::milliseconds(1), [&] { ++runs; });
    }
    aqr::detail::run_timers(aqr::detail::timer_clock::now() + std::chrono::seconds(1));
    CHECK(runs == 1);
}

TEST_CASE("core.every_keeps_schedule") {
    const auto start = aqr::detail::timer_clock::now();
    std::vector<aqr::detail::timer_clock::time_point> ticks;
    aqr::timer repeating;
    aqr::detail::timer starter(start, [&] {
        repeating = aqr::every(std::chrono::milliseconds(100), [&] { ticks.push_back(aqr::detail::timer_now()); });
    });
    aqr::detail::run_timers(start);
    const auto at = [&](int milliseconds) { return start + std::chrono::milliseconds(milliseconds); };
    aqr::detail::run_timers(at(130));
    CHECK(aqr::detail::next_timer_deadline() == at(200));
    aqr::detail::run_timers(at(560));
    CHECK(ticks.size() == 2);
    CHECK(aqr::detail::next_timer_deadline() == at(600));
    aqr::detail::run_timers(at(600));
    CHECK((ticks == std::vector{at(130), at(560), at(600)}));

    repeating.stop();
    CHECK(!aqr::detail::next_timer_deadline());
    CHECK_ABORTS(std::ignore = aqr::every(std::chrono::milliseconds(0), [] {}));
}

TEST_CASE("core.every_stopped_from_callback") {
    const auto start = aqr::detail::timer_clock::now();
    int remaining = 3;
    aqr::timer countdown;
    aqr::detail::timer starter(start, [&] {
        countdown = aqr::every(std::chrono::seconds(1), [&] {
            if (--remaining == 0) {
                countdown.stop();
            }
        });
    });
    aqr::detail::run_timers(start);

    for (int second = 1; second <= 5; ++second) {
        aqr::detail::run_timers(start + std::chrono::seconds(second));
    }

    CHECK(remaining == 0);
    CHECK(!countdown.running());
}

TEST_CASE("core.posted_work_runs_on_ui_thread") {
    const auto ui = aqr::ui_scheduler();
    std::vector<int> order;
    std::thread([&] {
        ui.post([&] { order.push_back(1); });
        ui.post([&] {
            order.push_back(2);
            ui.post([&] { order.push_back(3); });
        });
    }).join();
    CHECK(order.empty());
    CHECK(aqr::detail::run_posted());
    CHECK((order == std::vector{1, 2}));
    CHECK(aqr::detail::run_posted());
    CHECK((order == std::vector{1, 2, 3}));
    CHECK(!aqr::detail::run_posted());
}

TEST_CASE("core.posted_callback_aborts") {
    CHECK_ABORTS({
        aqr::ui_scheduler().post([] { throw std::runtime_error("Posted callback"); });
        aqr::detail::run_posted();
    });
}

TEST_CASE("core.ui_writer_writes_on_ui_thread") {
    aqr::signal value = 0;
    int seen = 0;
    aqr::effect watch([&] { seen = value(); });
    {
        const auto writer = aqr::ui_scheduler().writer(value);
        bool set = false;
        bool updated = false;
        std::thread([writer, &set, &updated] {
            set = writer.set(42);
            updated = writer.update([](int& current) { current += 1; });
        }).join();
        CHECK(set);
        CHECK(updated);
    }
    aqr::flush_updates();
    CHECK(seen == 0);
    CHECK(aqr::detail::run_posted());
    aqr::flush_updates();
    CHECK(seen == 43);

    std::thread([writer = aqr::ui_scheduler().writer(aqr::signal(0))] {}).join();
    CHECK(aqr::detail::run_posted());
    CHECK(!aqr::detail::run_posted());
}

TEST_CASE("core.closed_ui_queue_refuses_work") {
    const auto ui = aqr::ui_scheduler();
    int runs = 0;
    ui.post([&] { ++runs; });
    aqr::detail::close_ui_queue();
    CHECK(!aqr::detail::run_posted());
    CHECK(!ui.post([&] { ++runs; }));
    CHECK(runs == 0);
    CHECK(aqr::ui_scheduler().post([&] { ++runs; }));
    CHECK(aqr::detail::run_posted());
    CHECK(runs == 1);
}

TEST_CASE("core.signal_aborts_off_its_thread") {
    CHECK_ABORTS({ aqr::signal value = 0;
        std::thread([value] { value.set(1); }).join(); });
    CHECK_ABORTS({ auto value = std::optional(aqr::signal(0));
        std::thread([moved = std::move(*value)] {}).join(); });
    CHECK_ABORTS({ aqr::signal value = 0;
        std::thread([ui = aqr::ui_scheduler(), value] { std::ignore = ui.writer(value); }).join(); });
}

TEST_CASE("core.task_stops_when_destroyed") {
    std::atomic<bool> started = false;
    std::atomic<bool> stopped = false;
    {
        const aqr::task running = aqr::start_task([&](std::stop_token stop) {
            started = true;
            while (aqr::sleep_for(std::chrono::seconds(10), stop)) {
            }
            stopped = true;
        });
        while (!started) {
            std::this_thread::yield();
        }
    }
    CHECK(stopped);

    aqr::task stopped_early = aqr::start_task([](std::stop_token stop) { std::ignore = aqr::sleep_for(std::chrono::seconds(10), stop); });
    stopped_early.stop();
}

TEST_CASE("core.sleep_for") {
    const auto start = std::chrono::steady_clock::now();
    CHECK(aqr::sleep_for(std::chrono::milliseconds(5), {}));
    CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(5));
    std::stop_source source;
    source.request_stop();
    CHECK(!aqr::sleep_for(std::chrono::seconds(10), source.get_token()));
}

TEST_CASE("core.abort_callable") {
    struct action {
        std::unique_ptr<int> value = std::make_unique<int>(0);

        void operator()() & { std::abort(); }
    };

    CHECK(aqr::test::aborts(action{}));
}

TEST_CASE("core.valid_utf8") {
    using aqr::detail::valid_utf8;
    CHECK(valid_utf8(""));
    CHECK(valid_utf8("main"));
    CHECK(valid_utf8("\u00e9\u20ac\U0001f600"));
    // UTF-8 forbids overlong forms, surrogates, and values above U+10FFFF.
    CHECK(!valid_utf8("\xc3"));
    CHECK(!valid_utf8("\x80"));
    CHECK(!valid_utf8("\xc0\xaf"));
    CHECK(!valid_utf8("\xe0\x80\xaf"));
    CHECK(!valid_utf8("\xed\xa0\x80"));
    CHECK(!valid_utf8("\xf4\x90\x80\x80"));
    CHECK(!valid_utf8("\xe2\x82"));
}

TEST_CASE("core.transform_inverse") {
    const auto shown = aqr::transform{}.translate(10, -4).rotate(0.5f).scale(2, 3);
    const auto undone = shown.inverse();
    CHECK(undone.has_value());

    if (undone) {
        const aqr::point back = undone->apply(shown.apply({7, -2}));
        CHECK(std::abs(back.x - 7) < 1e-4f);
        CHECK(std::abs(back.y + 2) < 1e-4f);
    }

    CHECK(!aqr::transform{}.scale(0, 1).inverse());
}

TEST_CASE("core.path_builder") {
    using aqr::path_verb;
    aqr::path shape;
    shape.move_to({0, 0}).line_to({10, 0}).quad_to({10, 10}, {0, 10}).close().line_to({-5, 0});
    CHECK(std::ranges::equal(shape.verbs(), std::array{path_verb::move, path_verb::line, path_verb::quad, path_verb::close, path_verb::move, path_verb::line}));
    CHECK(shape.points().size() == 6);
    CHECK(shape.points()[4].x == 0);
    CHECK(shape.points()[4].y == 0);

    const aqr::path built = aqr::path{}.move_to({1, 1}).cubic_to({2, 2}, {3, 3}, {4, 4});
    CHECK(built.verbs().size() == 2);
    CHECK(built.points().size() == 4);

    const auto circle = aqr::path{}.arc({0, 0}, 10, 0, 2 * std::numbers::pi_v<float>).close();
    CHECK(circle.verbs().size() == 6);
    CHECK(circle.verbs()[0] == path_verb::move);
    CHECK(circle.verbs()[4] == path_verb::cubic);
    const aqr::point start = circle.points().front();
    const aqr::point quarter = circle.points()[3];
    const aqr::point end = circle.points().back();
    CHECK(std::abs(start.x) < 1e-4f);
    CHECK(std::abs(start.y + 10) < 1e-4f);
    CHECK(std::abs(quarter.x - 10) < 1e-4f);
    CHECK(std::abs(quarter.y) < 1e-4f);
    CHECK(std::abs(end.x) < 1e-4f);
    CHECK(std::abs(end.y + 10) < 1e-4f);

    const auto joined = aqr::path{}.move_to({0, 0}).arc({0, 0}, 5, 0, 1);
    CHECK(joined.verbs()[1] == path_verb::line);
    CHECK(joined.verbs().size() == 3);

    const auto stops = aqr::gradient::linear({10, 0}, {20, 0}, {{0, aqr::rgb(0xff0000)}, {1, aqr::rgb(0x0000ff)}});
    const aqr::point halfway = stops.placement.apply({0.5f, 0});
    CHECK(halfway.x == 15);
    CHECK(halfway.y == 0);
    const auto ring = aqr::gradient::radial({5, 5}, 2, {{0, aqr::rgb(0xff0000)}});
    CHECK(ring.shape == aqr::gradient_shape::radial);
    CHECK(ring.placement.apply({1, 0}).x == 7);

    CHECK_ABORTS(aqr::path{}.line_to({1, 1}));
    CHECK_ABORTS(aqr::path{}.move_to({std::numeric_limits<float>::infinity(), 0}));
    CHECK_ABORTS(aqr::path{}.arc({0, 0}, -1, 0, 1));
}

float halfway_curve(float progress) { return progress / 2; }

TEST_CASE("core.easing") {
    const aqr::easing bezier = aqr::ease_out;
    CHECK(bezier == aqr::easing(aqr::cubic_bezier{0, 0, 0.58f, 1}));
    CHECK(bezier != aqr::easing(aqr::linear));
    CHECK((bezier.bezier() && bezier.bezier()->x2 == 0.58f));
    CHECK(aqr::easing(halfway_curve) == aqr::easing(halfway_curve));
    CHECK(aqr::easing(halfway_curve)(0.5f) == 0.25f);
    CHECK(!aqr::easing(halfway_curve).bezier());

    const float scale = 3;
    const aqr::easing scaled = [scale](float progress) { return progress * scale; };
    const aqr::easing copied = scaled;
    CHECK(scaled == copied);
    CHECK(scaled != aqr::easing([scale](float progress) { return progress * scale; }));
    CHECK(scaled(0.5f) == 1.5f);
    CHECK(aqr::motion{aqr::tween{.curve = aqr::linear}} == aqr::motion{aqr::tween{.curve = aqr::linear}});
    CHECK(aqr::motion{aqr::tween{}} != aqr::motion{aqr::spring{}});
}

// Larger than the inline buffer, so it is stored on the heap.
struct large_counted_callable {
    static inline int alive = 0;
    std::unique_ptr<int> value;
    std::array<std::byte, 64> padding{};

    explicit large_counted_callable(int initial) : value(std::make_unique<int>(initial)) { ++alive; }
    large_counted_callable(large_counted_callable&& other) noexcept : value(std::move(other.value)) { ++alive; }
    ~large_counted_callable() { --alive; }

    int operator()(int offset) { return *value + offset; }
};

// Small enough for the inline buffer.
struct small_counted_callable {
    static inline int alive = 0;
    std::unique_ptr<int> value;

    explicit small_counted_callable(int initial) : value(std::make_unique<int>(initial)) { ++alive; }
    small_counted_callable(small_counted_callable&& other) noexcept : value(std::move(other.value)) { ++alive; }
    ~small_counted_callable() { --alive; }

    int operator()(int offset) { return *value + offset; }
};

int doubled(int value) { return value * 2; }

TEST_CASE("core.move_only_function_calls") {
    aqr::move_only_function<int(int)> small = small_counted_callable(3);
    aqr::move_only_function<int(int)> large = large_counted_callable(7);
    aqr::move_only_function<int(int)> pointer = &doubled;
    CHECK(small(1) == 4);
    CHECK(large(1) == 8);
    CHECK(pointer(5) == 10);

    aqr::move_only_function<int()> counter = [count = 0]() mutable { return ++count; };
    CHECK(counter() == 1);
    CHECK(counter() == 2);

    int calls = 0;
    aqr::move_only_function<void()> discards = [&calls] { return ++calls; };
    discards();
    CHECK(calls == 1);

    aqr::move_only_function<int(std::unique_ptr<int>)> sink = [](std::unique_ptr<int> value) { return *value; };
    CHECK(sink(std::make_unique<int>(9)) == 9);

    aqr::move_only_function<long(int)> converts = [](int value) { return value + 1; };
    CHECK(converts(1) == 2L);
}

TEST_CASE("core.move_only_function_empty") {
    aqr::move_only_function<void()> defaulted;
    aqr::move_only_function<void()> null = nullptr;
    CHECK(!defaulted);
    CHECK(defaulted == nullptr);
    CHECK(!null);

    void (*null_pointer)() = nullptr;
    aqr::move_only_function<void()> from_null_pointer = null_pointer;
    CHECK(!from_null_pointer);

    aqr::move_only_function<int()> empty_other;
    aqr::move_only_function<long()> from_empty_other = std::move(empty_other);
    CHECK(!from_empty_other);

    int calls = 0;
    aqr::move_only_function<void()> once = [&calls] { ++calls; };
    CHECK(once);
    CHECK(once != nullptr);
    if (auto taken = std::exchange(once, nullptr)) {
        taken();
    }
    CHECK(calls == 1);
    CHECK(!once);

    once = [&calls] { ++calls; };
    once = nullptr;
    CHECK(!once);
}

TEST_CASE("core.move_only_function_moves") {
    {
        aqr::move_only_function<int(int)> small = small_counted_callable(3);
        aqr::move_only_function<int(int)> large = large_counted_callable(7);

        auto moved = std::move(small);
        CHECK(!small);
        CHECK(moved(0) == 3);

        small = std::move(large);
        CHECK(!large);
        CHECK(small(0) == 7);

        auto& self = small;
        small = std::move(self);
        CHECK(small(0) == 7);

        small.swap(moved);
        CHECK(small(0) == 3);
        CHECK(moved(0) == 7);
        swap(small, moved);
        CHECK(small(0) == 7);
        CHECK(moved(0) == 3);

        small.swap(large);
        CHECK(!small);
        CHECK(large(0) == 7);

        std::vector<aqr::move_only_function<int(int)>> grown;
        for (int index = 0; index < 32; ++index) {
            if (index % 2 == 0) {
                grown.emplace_back(small_counted_callable(index));
            } else {
                grown.emplace_back(large_counted_callable(index));
            }
        }
        for (int index = 0; index < 32; ++index) {
            CHECK(grown[static_cast<std::size_t>(index)](0) == index);
        }

        moved = large_counted_callable(1);
        CHECK(moved(0) == 1);
    }
    CHECK(small_counted_callable::alive == 0);
    CHECK(large_counted_callable::alive == 0);
}

TEST_CASE("core.move_only_function_traits") {
    using function = aqr::move_only_function<int(int)>;
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<function>);
    STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<function>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<function>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<function>);
    STATIC_REQUIRE((std::same_as<function::result_type, int>));
    STATIC_REQUIRE((std::constructible_from<function, int (*)(int)>));
    STATIC_REQUIRE((std::constructible_from<function, small_counted_callable>));
    STATIC_REQUIRE_FALSE((std::constructible_from<function, int (*)(std::string)>));
    STATIC_REQUIRE_FALSE((std::constructible_from<function, void (*)()>));
    STATIC_REQUIRE_FALSE(std::is_convertible_v<function, bool>);
}

namespace {

class scoped_time_zone {
public:
    explicit scoped_time_zone(const char* zone) {
        if (auto previous = aqr::detail::environment_variable("TZ")) {
            previous_ = std::move(*previous);
        }
        set(zone);
    }

    scoped_time_zone(const scoped_time_zone&) = delete;
    scoped_time_zone& operator=(const scoped_time_zone&) = delete;

    ~scoped_time_zone() { set(previous_ ? previous_->c_str() : nullptr); }

private:
    static void set(const char* zone) {
#ifdef _WIN32
        _putenv_s("TZ", zone ? zone : "");
        _tzset();
#else
        if (zone) {
            setenv("TZ", zone, 1);
        } else {
            unsetenv("TZ");
        }
        tzset();
#endif
    }

    std::optional<std::string> previous_;
};

}

TEST_CASE("core.to_local") {
    using namespace std::chrono;
    const auto utc = sys_days{2024y / March / 31} + 23h + 30min + 15s;

    {
        // POSIX offsets run west of UTC, so AQR-2 is two hours ahead of it.
        scoped_time_zone zone("AQR-2");
        CHECK(aqr::to_local(utc) == local_days{2024y / April / 1} + 1h + 30min + 15s);
        CHECK(aqr::to_local(utc + 999ms) == aqr::to_local(utc));
    }

    {
        scoped_time_zone zone("AQR+5");
        CHECK(aqr::to_local(utc) == local_days{2024y / March / 31} + 18h + 30min + 15s);
    }

    {
        scoped_time_zone zone("UTC0");
        CHECK(aqr::to_local(utc) == local_seconds{utc.time_since_epoch()});
        CHECK(std::format("{:%H:%M:%S}", aqr::to_local(utc)) == "23:30:15");
    }
}
