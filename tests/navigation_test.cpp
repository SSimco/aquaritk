#include <catch2/catch_test_macros.hpp>

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;

#include "widgets_helpers.hpp"

namespace {

struct home_route {};

struct detail_route {
    explicit detail_route(int value) : value(value) {}
    const int value;
};

struct other_route {};

struct move_only_route {
    std::unique_ptr<int> value;
};

template <class Route, class... Matchers>
concept can_create_navigation = requires(Route route, Matchers... matchers) {
    aqr::navigation_manager(std::move(route), std::move(matchers)...);
};

template <class Manager, class Route>
concept can_navigate = requires(const Manager& manager, Route route) {
    manager.navigate(std::move(route));
};

using home_matcher = decltype([](home_route) { return aqr::element{}; });
using detail_matcher = decltype([](const detail_route&) noexcept { return aqr::element{}; });
using invalid_matcher = decltype([](home_route) { return 1; });
using move_only_matcher = decltype([](const move_only_route&) { return aqr::element{}; });
using route_manager = aqr::navigation_manager<home_route, detail_route>;
using managed_home_matcher = decltype([](home_route, const route_manager&) { return aqr::element{}; });
using managed_detail_matcher = decltype([](const detail_route&, route_manager) mutable noexcept { return aqr::element{}; });
using invalid_managed_matcher = decltype([](home_route, const aqr::navigation_manager<home_route>&) { return 1; });
using wrong_manager_matcher = decltype([](home_route, const aqr::navigation_manager<other_route>&) { return aqr::element{}; });
using generic_home_matcher = decltype([](home_route, const auto&) -> aqr::element { return {}; });
using generic_detail_matcher = decltype([](const detail_route&, auto) mutable noexcept -> aqr::element { return {}; });
using forwarding_manager_matcher = decltype([](home_route, auto&&) -> aqr::element { return {}; });
using invalid_generic_matcher = decltype([](home_route, auto) -> int { return 1; });
using generic_route_matcher = decltype([](auto, const route_manager&) -> aqr::element { return {}; });
using generic_unary_matcher = decltype([](auto) -> aqr::element { return {}; });
using fully_generic_matcher = decltype([](auto, auto) -> aqr::element { return {}; });

static_assert(can_create_navigation<home_route, home_matcher>);
static_assert(can_create_navigation<detail_route, home_matcher, detail_matcher>);
static_assert(!can_create_navigation<home_route>);
static_assert(!can_create_navigation<home_route, home_matcher, home_matcher>);
static_assert(!can_create_navigation<home_route, invalid_matcher>);
static_assert(!can_create_navigation<home_route, int>);
static_assert(!can_create_navigation<other_route, home_matcher>);
static_assert(!can_create_navigation<move_only_route, move_only_matcher>);
static_assert(can_create_navigation<home_route, managed_home_matcher, detail_matcher>);
static_assert(can_create_navigation<detail_route, home_matcher, managed_detail_matcher>);
static_assert(can_create_navigation<home_route, managed_home_matcher, managed_detail_matcher>);
static_assert(!can_create_navigation<home_route, invalid_managed_matcher>);
static_assert(!can_create_navigation<home_route, wrong_manager_matcher>);
static_assert(can_create_navigation<home_route, generic_home_matcher, generic_detail_matcher>);
static_assert(can_create_navigation<home_route, generic_home_matcher, detail_matcher>);
static_assert(can_create_navigation<detail_route, home_matcher, generic_detail_matcher>);
static_assert(can_create_navigation<home_route, forwarding_manager_matcher>);
static_assert(!can_create_navigation<home_route, invalid_generic_matcher>);
static_assert(!can_create_navigation<home_route, home_matcher, generic_route_matcher>);
static_assert(!can_create_navigation<home_route, home_matcher, generic_unary_matcher>);
static_assert(!can_create_navigation<home_route, home_matcher, fully_generic_matcher>);
using inferred_manager = decltype(aqr::navigation_manager(detail_route{10}, home_matcher{}, detail_matcher{}));
using generic_manager = decltype(aqr::navigation_manager(detail_route{10}, generic_home_matcher{}, generic_detail_matcher{}));
static_assert(std::same_as<generic_manager, route_manager>);
static_assert(std::same_as<inferred_manager, aqr::navigation_manager<home_route, detail_route>>);
static_assert(std::constructible_from<inferred_manager, home_route, home_matcher, detail_matcher>);
static_assert(std::constructible_from<inferred_manager, detail_route, detail_matcher, home_matcher>);
static_assert(std::constructible_from<inferred_manager, detail_route, managed_detail_matcher, managed_home_matcher>);
static_assert(std::constructible_from<inferred_manager, detail_route, generic_detail_matcher, generic_home_matcher>);
static_assert(!std::constructible_from<inferred_manager, home_route, home_matcher>);
static_assert(!std::constructible_from<inferred_manager, home_route, home_matcher, home_matcher>);
static_assert(!std::constructible_from<inferred_manager, other_route, home_matcher, detail_matcher>);
static_assert(!std::constructible_from<aqr::navigation_manager<home_route>, home_route, detail_matcher>);
static_assert(can_navigate<aqr::navigation_manager<home_route, detail_route>, detail_route>);
static_assert(!can_navigate<aqr::navigation_manager<home_route>, other_route>);

struct navigation_page : aqr::detail::node {
    explicit navigation_page(int value) : value(value) {}

    int value;
    int local_count = 0;
    int mounts = 0;
    int unmounts = 0;
    int prepares = 0;
    mutable int paints = 0;
    std::function<void()> on_mount;
    std::function<void()> on_unmount;

    void inspect(aqr::diagnostics& into) const override { into.kind("page").add("value", value); }
    aqr::size natural_size(float) override { return {static_cast<float>(value), 20}; }
    void prepare() override { ++prepares; }
    void paint(aqr::canvas&) const override { ++paints; }
    bool accepts_focus() const override { return true; }

    bool describe_accessibility(aqr::a11y::node& into) const override {
        into.role = aqr::a11y::role::button;
        into.name = describe();
        return true;
    }

    bool on_mouse(const aqr::mouse_event& event) override {
        if (event.type == aqr::mouse_event_type::press && event.button == aqr::mouse_button::left) {
            ++local_count;
            return true;
        }

        return false;
    }

    void mount(const aqr::detail::mount_context& context) override {
        ++mounts;
        node::mount(context);
        const auto callback = on_mount;

        if (callback) {
            callback();
        }
    }

    void unmount() override {
        ++unmounts;
        node::unmount();
        const auto callback = on_unmount;

        if (callback) {
            callback();
        }
    }
};

aqr::element home_function(home_route) {
    return aqr::element(std::make_shared<navigation_page>(10));
}

aqr::element detail_function(const detail_route& route) noexcept {
    return aqr::element(std::make_shared<navigation_page>(route.value));
}

aqr::element managed_home_function(home_route, const route_manager& manager) {
    CHECK(std::holds_alternative<home_route>(manager.current()));
    return aqr::button("Open details").on_click([manager] { manager.navigate(detail_route{20}); });
}

aqr::element managed_detail_function(const detail_route& route, route_manager manager) noexcept {
    CHECK(std::get<detail_route>(manager.current()).value == route.value);
    return aqr::button(std::format("Back from {}", route.value)).on_click([manager] { manager.back(); });
}

void arrange_navigation(const aqr::element& view) {
    const auto size = view.measure(1);
    view.arrange({0, 0, size.width, size.height});
}

using namespace std::chrono_literals;
constexpr auto navigation_t0 = std::chrono::steady_clock::time_point{};

struct navigation_animation_fixture {
    std::vector<std::shared_ptr<navigation_page>> pages;
    aqr::navigation_manager<detail_route> manager;
    aqr::navigation view;
    aqr::glyph_atlas atlas;

    explicit navigation_animation_fixture(aqr::navigation_transition kind)
        : manager(detail_route{10}, [this](detail_route route) {
              auto page = std::make_shared<navigation_page>(route.value);
              pages.push_back(page);
              return aqr::element(std::move(page));
          }),
          view(aqr::navigation(manager).transition(kind, aqr::tween{.duration = 100ms, .curve = aqr::linear})) {
        layout();
    }

    void layout(float width = 100) {
        view.measure(1);
        view.arrange({0, 0, width, 30});
    }

    void navigate(int value) {
        manager.navigate(detail_route{value});
        aqr::flush_updates();
        layout();
    }

    void advance(std::chrono::steady_clock::time_point now) {
        aqr::advance_animations(now);
        aqr::flush_updates();
    }

    aqr::canvas paint() {
        aqr::canvas frame(atlas, 1);
        view.paint(frame);
        return frame;
    }
};

}

TEST_CASE("navigation.manager_history_and_observers") {
    const aqr::navigation_manager manager(detail_route{20}, home_function, detail_function);
    const auto copy = manager;
    CHECK(std::get<detail_route>(manager.current()).value == 20);
    CHECK(!manager.can_go_back());
    CHECK(!manager.back());

    std::vector<std::pair<std::size_t, bool>> observed;
    aqr::effect watch([&] { observed.emplace_back(manager.current().index(), manager.can_go_back()); });
    copy.navigate(home_route{});
    CHECK(std::holds_alternative<home_route>(manager.current()));
    aqr::flush_updates();
    REQUIRE(observed.size() == 2);
    CHECK((observed.back() == std::pair<std::size_t, bool>{0, true}));
    copy.navigate(detail_route{40});
    CHECK(std::get<detail_route>(manager.current()).value == 40);
    CHECK(manager.back());
    CHECK(std::holds_alternative<home_route>(copy.current()));
    CHECK(manager.back());
    CHECK(std::get<detail_route>(copy.current()).value == 20);
    aqr::flush_updates();
    CHECK((observed.back() == std::pair<std::size_t, bool>{1, false}));
    const auto runs = observed.size();
    CHECK(!manager.back());
    aqr::flush_updates();
    CHECK(observed.size() == runs);
}

TEST_CASE("navigation.retains_pages_per_history_entry") {
    int factories = 0;
    std::vector<std::weak_ptr<navigation_page>> pages;
    const aqr::navigation_manager manager(detail_route{10}, [&](const detail_route& route) {
        ++factories;
        auto page = std::make_shared<navigation_page>(route.value);
        pages.push_back(page);
        return aqr::element(std::move(page));
    });
    const auto view = aqr::navigation(manager);
    CHECK(factories == 0);
    CHECK(view.describe() == "navigation[empty]");
    arrange_navigation(view);
    REQUIRE(pages.size() == 1);
    const auto initial = pages[0].lock();
    REQUIRE(initial);
    initial->local_count = 7;
    CHECK(initial->mounts == 1);

    manager.navigate(detail_route{10});
    aqr::flush_updates();
    REQUIRE(pages.size() == 2);
    CHECK(initial->unmounts == 1);
    CHECK(pages[1].lock()->mounts == 1);
    CHECK(pages[1].lock()->local_count == 0);
    CHECK(manager.back());
    aqr::flush_updates();
    CHECK(pages[1].expired());
    CHECK(factories == 2);
    CHECK(initial->local_count == 7);
    CHECK(initial->mounts == 2);

    manager.navigate(detail_route{30});
    manager.navigate(detail_route{40});
    aqr::flush_updates();
    CHECK(factories == 3);
    CHECK(view.describe() == "navigation[page(40)]");
    CHECK(manager.back());
    aqr::flush_updates();
    CHECK(factories == 4);
    CHECK(view.describe() == "navigation[page(30)]");
}

TEST_CASE("navigation.inactive_pages_stop_effects_and_remount") {
    aqr::signal changes = 0;
    int home_runs = 0;
    std::shared_ptr<navigation_page> home;
    const aqr::navigation_manager manager(
        home_route{},
        [&](home_route) {
            home = std::make_shared<navigation_page>(10);
            home->add_effect([&] {
                changes();
                ++home_runs;
            });
            return aqr::element(home);
        },
        detail_function
    );
    const auto view = aqr::navigation(manager);
    arrange_navigation(view);
    CHECK(home_runs == 1);
    manager.navigate(detail_route{20});
    aqr::flush_updates();
    changes.set(1);
    aqr::flush_updates();
    CHECK(home_runs == 1);
    CHECK(manager.back());
    aqr::flush_updates();
    CHECK(home_runs == 2);

    aqr::detail::element_access::unmount(view);
    changes.set(2);
    aqr::flush_updates();
    CHECK(home_runs == 2);
    manager.navigate(detail_route{30});
    aqr::flush_updates();
    arrange_navigation(view);
    CHECK(view.describe() == "navigation[page(30)]");
    CHECK(manager.back());
    aqr::flush_updates();
    CHECK(home_runs == 3);
    CHECK(home->mounts == 3);
}

TEST_CASE("navigation.widgets_have_separate_page_instances") {
    int factories = 0;
    const aqr::navigation_manager manager(home_route{}, [&, count = std::make_unique<int>(0)](home_route) mutable noexcept {
        ++factories;
        return aqr::element(std::make_shared<navigation_page>(++*count));
    });
    const auto first = aqr::navigation(manager);
    const auto second = aqr::navigation(manager);
    arrange_navigation(first);
    arrange_navigation(second);
    CHECK(first.describe() == "navigation[page(1)]");
    CHECK(second.describe() == "navigation[page(2)]");
    manager.navigate(home_route{});
    aqr::flush_updates();
    CHECK(factories == 4);
    CHECK(manager.back());
    aqr::flush_updates();
    CHECK(factories == 4);
    CHECK(first.describe() == "navigation[page(1)]");
    CHECK(second.describe() == "navigation[page(2)]");
}

TEST_CASE("navigation.forwards_layout_input_focus_and_accessibility") {
    const auto first = std::make_shared<navigation_page>(10);
    const auto second = std::make_shared<navigation_page>(40);
    const aqr::navigation_manager manager(
        home_route{},
        [first](home_route) { return aqr::element(first); },
        [second](detail_route) { return aqr::element(second); }
    );
    const auto view = aqr::navigation(manager);
    arrange_navigation(view);
    CHECK(view.measure(1).width == 10);
    aqr::detail::element_access::prepare(view);
    CHECK(first->prepares > 0);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    view.paint(frame);
    CHECK(first->paints == 1);
    aqr::detail::mouse_dispatcher mouse;
    click_at(mouse, view, {5, 5});
    CHECK(first->local_count == 1);
    CHECK(focused_in(view) == first);
    const auto updates = aqr::detail::element_access::updates(view);
    updates->needs_layout = updates->needs_paint = updates->needs_accessibility = false;

    manager.navigate(detail_route{40});
    aqr::flush_updates();
    CHECK(!focused_in(view));
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    CHECK(updates->needs_accessibility);
    arrange_navigation(view);
    CHECK(view.measure(1).width == 40);
    CHECK(same_rect(second->bounds(), {0, 0, 40, 20}));
    CHECK(view.hit_test({30, 5}) == second);
    CHECK(press(view, aqr::key::tab));
    CHECK(focused_in(view) == second);

    aqr::a11y::tree_update update;
    aqr::detail::accessibility_targets targets;
    const auto children = aqr::detail::collect_accessibility(view, update, targets);
    REQUIRE(children.size() == 1);
    REQUIRE(update.nodes.size() == 1);
    CHECK(update.nodes.front().second.name == "page(40)");
}

TEST_CASE("navigation.matcher_can_change_the_route") {
    const aqr::navigation_manager manager(
        home_route{},
        [](home_route, const route_manager& manager) {
            manager.navigate(detail_route{30});
            aqr::flush_updates();
            return aqr::element(std::make_shared<navigation_page>(10));
        },
        detail_function
    );
    const auto view = aqr::navigation(manager);
    arrange_navigation(view);
    aqr::flush_updates();
    CHECK(view.describe() == "navigation[page(30)]");
    CHECK(manager.can_go_back());
}

TEST_CASE("navigation.mount_callback_can_change_the_route") {
    std::shared_ptr<navigation_page> first;
    const aqr::navigation_manager manager(
        home_route{},
        [&](home_route, route_manager manager) {
            first = std::make_shared<navigation_page>(10);
            first->on_mount = [manager] {
                manager.navigate(detail_route{30});
                aqr::flush_updates();
            };
            return aqr::element(first);
        },
        detail_function
    );
    const auto view = aqr::navigation(manager);
    arrange_navigation(view);
    aqr::flush_updates();
    CHECK(view.describe() == "navigation[page(30)]");
    CHECK(first->mounts == 1);
    CHECK(first->unmounts == 1);
}

TEST_CASE("navigation.matcher_can_unmount_and_remount_the_widget") {
    std::optional<aqr::navigation> exposed;
    aqr::signal source = aqr::light_theme();
    aqr::signal replacement = aqr::dark_theme();
    auto page = std::make_shared<navigation_page>(10);
    const aqr::navigation_manager manager(home_route{}, [&](home_route) {
        aqr::detail::element_access::unmount(*exposed);
        aqr::detail::element_access::mount(*exposed, replacement);
        return aqr::element(page);
    });
    exposed.emplace(manager);
    aqr::detail::element_access::mount(*exposed, source);
    aqr::flush_updates();
    CHECK(exposed->describe() == "navigation[page(10)]");
    CHECK(page->mounts == 1);
    REQUIRE(page->theme_source());
    CHECK(page->theme_source()->same_source(replacement));
}

TEST_CASE("navigation.pages_do_not_retain_the_widget") {
    std::weak_ptr<navigation_page> weak_page;
    const aqr::navigation_manager manager(home_route{}, [&](home_route, const aqr::navigation_manager<home_route>& manager) {
        auto page = std::make_shared<navigation_page>(10);
        page->on_mount = [manager] { CHECK(!manager.can_go_back()); };
        weak_page = page;
        return aqr::element(std::move(page));
    });
    {
        const auto view = aqr::navigation(manager);
        arrange_navigation(view);
        CHECK(!weak_page.expired());
    }
    CHECK(weak_page.expired());
    CHECK(!manager.can_go_back());
}

TEST_CASE("navigation.managed_matchers_work_after_the_original_manager_is_destroyed") {
    const auto view = [] {
        const aqr::navigation_manager manager(home_route{}, managed_home_function, managed_detail_function);
        return aqr::navigation(manager);
    }();
    arrange_navigation(view);
    CHECK(view.describe().contains("Open details"));
    CHECK(press(view, aqr::key::tab));
    CHECK(press(view, aqr::key::enter));
    aqr::flush_updates();
    arrange_navigation(view);
    CHECK(view.describe().contains("Back from 20"));
    CHECK(press(view, aqr::key::tab));
    CHECK(press(view, aqr::key::enter));
    aqr::flush_updates();
    CHECK(view.describe().contains("Open details"));
}

TEST_CASE("navigation.managed_matchers_can_keep_move_only_state") {
    const aqr::navigation_manager manager(
        home_route{},
        [count = std::make_unique<int>(0)](home_route, const auto& manager) mutable noexcept -> aqr::element {
            static_assert(std::same_as<std::remove_cvref_t<decltype(manager)>, aqr::navigation_manager<home_route>>);
            CHECK(manager.can_go_back() == (*count != 0));
            return aqr::element(std::make_shared<navigation_page>(++*count));
        }
    );
    const auto view = aqr::navigation(manager);
    arrange_navigation(view);
    CHECK(view.describe() == "navigation[page(1)]");
    manager.navigate(home_route{});
    aqr::flush_updates();
    CHECK(view.describe() == "navigation[page(2)]");
}

TEST_CASE("navigation.generic_matchers_receive_the_deduced_manager") {
    const auto view = [] {
        const aqr::navigation_manager manager(
            home_route{},
            [](home_route, const auto& manager) -> aqr::element {
                static_assert(std::same_as<std::remove_cvref_t<decltype(manager)>, route_manager>);
                CHECK(std::holds_alternative<home_route>(manager.current()));
                return aqr::button("Open details").on_click([manager] { manager.navigate(detail_route{30}); });
            },
            [](const detail_route& route, auto manager) -> aqr::element {
                static_assert(std::same_as<decltype(manager), route_manager>);
                CHECK(std::get<detail_route>(manager.current()).value == route.value);
                return aqr::button(std::format("Back from {}", route.value)).on_click([manager] { manager.back(); });
            }
        );
        return aqr::navigation(manager);
    }();
    arrange_navigation(view);
    CHECK(view.describe().contains("Open details"));
    CHECK(press(view, aqr::key::tab));
    CHECK(press(view, aqr::key::enter));
    aqr::flush_updates();
    arrange_navigation(view);
    CHECK(view.describe().contains("Back from 30"));
    CHECK(press(view, aqr::key::tab));
    CHECK(press(view, aqr::key::enter));
    aqr::flush_updates();
    CHECK(view.describe().contains("Open details"));
}

TEST_CASE("navigation.generic_matchers_accept_forwarding_manager_references") {
    const aqr::navigation_manager manager(home_route{}, [](home_route, auto&& manager) -> aqr::element {
        CHECK(!manager.can_go_back());
        return aqr::element(std::make_shared<navigation_page>(10));
    });
    const auto view = aqr::navigation(manager);
    arrange_navigation(view);
    CHECK(view.describe() == "navigation[page(10)]");
}

TEST_CASE("navigation.managed_matchers_do_not_retain_the_manager") {
    std::weak_ptr<int> lifetime;
    {
        const auto held = std::make_shared<int>(0);
        lifetime = held;
        const aqr::navigation_manager manager(
            home_route{},
            [held](home_route, aqr::navigation_manager<home_route> manager) {
                ++*held;
                return aqr::button("Open another page").on_click([manager] { manager.navigate(home_route{}); });
            }
        );
        const auto view = aqr::navigation(manager);
        arrange_navigation(view);
        CHECK(*held == 1);
    }
    CHECK(lifetime.expired());
}

TEST_CASE("navigation.fade_keeps_the_outgoing_page_until_completion") {
    navigation_animation_fixture app(aqr::navigation_transition::fade);
    CHECK(!aqr::animations_running());
    app.pages[0]->local_count = 7;
    app.navigate(20);
    REQUIRE(app.pages.size() == 2);
    CHECK(app.pages[0]->mounts == 1);
    CHECK(app.pages[0]->unmounts == 0);
    CHECK(app.pages[0]->inert());
    CHECK(!app.pages[1]->inert());
    CHECK(aqr::animations_running());
    app.paint();
    CHECK(app.pages[0]->paints == 1);
    CHECK(app.pages[1]->paints == 0);

    app.advance(navigation_t0);
    app.advance(navigation_t0 + 50ms);
    const auto frame = app.paint();
    const auto layers = frame.layer_table();
    REQUIRE(layers.size() == 3);
    CHECK(std::abs(std::get<2>(layers[1].offset) - 0.5f) < 0.001f);
    CHECK(std::abs(std::get<2>(layers[2].offset) - 0.5f) < 0.001f);
    CHECK(app.pages[0]->paints == 2);
    CHECK(app.pages[1]->paints == 1);

    aqr::detail::mouse_dispatcher mouse;
    click_at(mouse, app.view, {5, 5});
    CHECK(app.pages[0]->local_count == 7);
    CHECK(app.pages[1]->local_count == 1);
    CHECK(focused_in(app.view) == app.pages[1]);
    aqr::a11y::tree_update update;
    aqr::detail::accessibility_targets targets;
    const auto children = aqr::detail::collect_accessibility(app.view, update, targets);
    REQUIRE(children.size() == 1);
    REQUIRE(update.nodes.size() == 1);
    CHECK(update.nodes.front().second.name == "page(20)");

    app.advance(navigation_t0 + 100ms);
    CHECK(app.pages[0]->unmounts == 1);
    CHECK(app.pages[1]->unmounts == 0);
    CHECK(!aqr::animations_running());
    CHECK(app.manager.back());
    aqr::flush_updates();
    app.layout();
    CHECK(!focused_in(app.view));
    app.advance(navigation_t0 + 200ms);
    app.advance(navigation_t0 + 300ms);
    CHECK(app.pages.size() == 2);
    CHECK(app.pages[0]->mounts == 2);
    CHECK(app.pages[0]->local_count == 7);
    CHECK(app.pages[1]->unmounts == 1);
}

TEST_CASE("navigation.slide_uses_the_viewport_and_reverses_for_back") {
    navigation_animation_fixture app(aqr::navigation_transition::slide);
    app.navigate(20);
    CHECK(app.pages[0]->bounds().x == 0);
    CHECK(app.pages[1]->bounds().x == 100);
    app.advance(navigation_t0);
    app.advance(navigation_t0 + 50ms);
    CHECK(std::abs(app.pages[0]->bounds().x + 50) < 0.001f);
    CHECK(std::abs(app.pages[1]->bounds().x - 50) < 0.001f);
    CHECK(!app.view.hit_test({25, 5}));
    CHECK(app.view.hit_test({75, 5}) == app.pages[1]);
    CHECK(!app.view.hit_test({105, 5}));
    app.layout(200);
    CHECK(std::abs(app.pages[0]->bounds().x + 100) < 0.001f);
    CHECK(std::abs(app.pages[1]->bounds().x - 100) < 0.001f);

    CHECK(app.manager.back());
    aqr::flush_updates();
    app.layout();
    CHECK(app.pages[0]->bounds().x == -100);
    CHECK(app.pages[1]->bounds().x == 0);
    app.advance(navigation_t0 + 200ms);
    app.advance(navigation_t0 + 250ms);
    CHECK(std::abs(app.pages[0]->bounds().x + 50) < 0.001f);
    CHECK(std::abs(app.pages[1]->bounds().x - 50) < 0.001f);
    app.advance(navigation_t0 + 300ms);
    CHECK(app.pages[0]->bounds().x == 0);
    CHECK(app.pages[1]->unmounts == 1);
    CHECK(!aqr::animations_running());
}

TEST_CASE("navigation.later_routes_cancel_previous_transitions") {
    navigation_animation_fixture app(aqr::navigation_transition::fade);
    app.navigate(20);
    app.advance(navigation_t0);
    app.advance(navigation_t0 + 50ms);
    app.navigate(30);
    CHECK(app.pages[0]->unmounts == 1);
    CHECK(app.pages[1]->unmounts == 0);
    CHECK(app.pages[2]->mounts == 1);
    app.advance(navigation_t0 + 100ms);
    CHECK(app.pages[1]->unmounts == 0);
    app.advance(navigation_t0 + 200ms);
    CHECK(app.pages[1]->unmounts == 1);
    CHECK(app.pages[2]->unmounts == 0);
    CHECK(app.view.describe() == "navigation[page(30)]");
    CHECK(!aqr::animations_running());
}

TEST_CASE("navigation.removed_pages_live_until_their_transition_ends") {
    std::vector<std::weak_ptr<navigation_page>> pages;
    const aqr::navigation_manager manager(detail_route{10}, [&](detail_route route) {
        auto page = std::make_shared<navigation_page>(route.value);
        pages.push_back(page);
        return aqr::element(std::move(page));
    });
    const auto view = aqr::navigation(manager).transition(aqr::navigation_transition::fade, aqr::tween{.duration = 100ms});
    arrange_navigation(view);
    manager.navigate(detail_route{20});
    aqr::flush_updates();
    aqr::advance_animations(navigation_t0);
    aqr::advance_animations(navigation_t0 + 100ms);
    aqr::flush_updates();
    REQUIRE(pages.size() == 2);
    CHECK(manager.back());
    aqr::flush_updates();
    CHECK(!pages[1].expired());
    aqr::advance_animations(navigation_t0 + 200ms);
    aqr::advance_animations(navigation_t0 + 300ms);
    aqr::flush_updates();
    CHECK(pages[1].expired());
}

TEST_CASE("navigation.unmount_cancels_transitions_and_remounts_at_rest") {
    navigation_animation_fixture app(aqr::navigation_transition::slide);
    app.navigate(20);
    app.advance(navigation_t0);
    app.advance(navigation_t0 + 50ms);
    aqr::detail::element_access::unmount(app.view);
    CHECK(app.pages[0]->unmounts == 1);
    CHECK(app.pages[1]->unmounts == 1);
    CHECK(!aqr::animations_running());
    app.layout();
    CHECK(app.pages[1]->mounts == 2);
    CHECK(app.pages[1]->bounds().x == 0);
    app.advance(navigation_t0 + 500ms);
    CHECK(app.pages[1]->unmounts == 1);
    CHECK(!aqr::animations_running());
}

TEST_CASE("navigation.transition_configuration_applies_to_existing_pages") {
    navigation_animation_fixture app(aqr::navigation_transition::none);
    app.view.transition(aqr::navigation_transition::fade, aqr::tween{.duration = 100ms});
    app.navigate(20);
    CHECK(aqr::animations_running());
    app.view.transition(aqr::navigation_transition::none);
    CHECK(!aqr::animations_running());
    CHECK(app.pages[0]->unmounts == 2);
    app.navigate(30);
    CHECK(!aqr::animations_running());
    CHECK(app.view.describe() == "navigation[page(30)]");
}

TEST_CASE("navigation.transition_completion_can_start_another_route") {
    navigation_animation_fixture app(aqr::navigation_transition::fade);
    bool changed = false;
    app.pages[0]->on_unmount = [&] {
        if (!std::exchange(changed, true)) {
            app.manager.navigate(detail_route{30});
            aqr::flush_updates();
        }
    };
    app.navigate(20);
    app.advance(navigation_t0);
    app.advance(navigation_t0 + 100ms);
    CHECK(changed);
    CHECK(app.view.describe() == "navigation[page(30)]");
    CHECK(aqr::animations_running());
    app.advance(navigation_t0 + 200ms);
    app.advance(navigation_t0 + 300ms);
    CHECK(!aqr::animations_running());
    CHECK(app.pages[2]->unmounts == 0);
}

TEST_CASE("navigation.transitions_honor_reduced_motion") {
    struct restore_motion {
        ~restore_motion() { aqr::detail::set_reduced_motion(false); }
    } restore;
    navigation_animation_fixture app(aqr::navigation_transition::slide);
    app.view.transition(aqr::navigation_transition::slide, aqr::spring{});
    aqr::detail::set_reduced_motion(true);
    app.navigate(20);
    app.advance(navigation_t0);
    CHECK(!aqr::animations_running());
    CHECK(app.pages[0]->unmounts == 1);
    CHECK(app.pages[1]->bounds().x == 0);
}

TEST_CASE("navigation.outgoing_page_can_remount_the_widget_during_unmount") {
    navigation_animation_fixture app(aqr::navigation_transition::fade);
    aqr::signal replacement = aqr::dark_theme();
    app.navigate(20);
    app.pages[0]->on_unmount = [&] { aqr::detail::element_access::mount(app.view, replacement); };
    aqr::detail::element_access::unmount(app.view);
    CHECK(app.pages[0]->unmounts == 1);
    CHECK(app.pages[1]->unmounts == 0);
    REQUIRE(app.pages[1]->theme_source());
    CHECK(app.pages[1]->theme_source()->same_source(replacement));
    CHECK(!aqr::animations_running());
    app.advance(navigation_t0 + 500ms);
    CHECK(app.pages[1]->unmounts == 0);
}

TEST_CASE("navigation.transitions_keep_content_below_the_outgoing_heading_visible") {
    for (const auto kind : {aqr::navigation_transition::slide, aqr::navigation_transition::fade}) {
        CAPTURE(kind == aqr::navigation_transition::slide);
        const auto lower_content = aqr::draw(aqr::size{120, 80}, [](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
            target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff00ff));
        });
        const auto home = aqr::column(aqr::label("Home"), lower_content, aqr::button("About"))
                              .spacing(8)
                              .padding(aqr::insets::uniform(8));
        const auto about = aqr::label("Navigation example").margin(aqr::insets::uniform(8));
        const aqr::navigation_manager manager(
            home_route{},
            [home](home_route) { return home; },
            [about](other_route) { return about; }
        );
        const auto view = aqr::navigation(manager).transition(kind, aqr::tween{.duration = 100ms, .curve = aqr::linear});
        const auto shown = aqr::window(aqr::column(aqr::button("Back"), aqr::label("History size"), view).spacing(16));
        aqr::glyph_atlas atlas;
        const auto paint = [&] {
            aqr::canvas frame(atlas, 1);
            aqr::paint_window(shown, {480, 320}, frame);
            return frame;
        };
        const auto check_lower_content = [&](const aqr::canvas& frame) {
            const auto bounds = node_of(lower_content)->bounds();
            const auto layers = frame.layer_table();
            bool found = false;

            for (const auto& batch : frame.batches()) {
                const auto instances = frame.instances().subspan(batch.first_instance, batch.instance_count);
                const bool contains_marker = std::ranges::any_of(instances, [](const auto& instance) {
                    return instance.color[0] == 1 && instance.color[1] == 0 && instance.color[2] == 1;
                });

                if (!contains_marker) {
                    continue;
                }

                found = true;
                const auto clip = frame.device_clip(batch, layers);
                REQUIRE(clip);
                CHECK(clip->y <= bounds.y);
                CHECK(clip->y + clip->height >= bounds.y + bounds.height);
            }

            CHECK(found);
        };
        check_lower_content(paint());
        const float initial_height = node_of(view)->bounds().height;
        manager.navigate(other_route{});
        aqr::flush_updates();
        check_lower_content(paint());
        CHECK(node_of(view)->bounds().height >= initial_height);
        aqr::advance_animations(navigation_t0);
        aqr::advance_animations(navigation_t0 + 50ms);
        aqr::flush_updates();
        check_lower_content(paint());
        CHECK(node_of(view)->bounds().height >= initial_height);
        aqr::advance_animations(navigation_t0 + 100ms);
        aqr::flush_updates();
        paint();
        CHECK(node_of(view)->bounds().height < initial_height);
        CHECK(view.describe().contains("Navigation example"));
    }
}

TEST_CASE("navigation.transitions_preserve_both_pages_preferred_sizes") {
    const auto home = aqr::draw(aqr::size{200, 120}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {})
                          .min_width(0)
                          .min_height(0)
                          .max_width(300)
                          .max_height(180);
    const auto about = aqr::draw(aqr::size{40, 20}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}).width(40).height(20);
    const aqr::navigation_manager manager(
        home_route{},
        [home](home_route) { return home; },
        [about](other_route) { return about; }
    );
    const auto view = aqr::navigation(manager).transition(aqr::navigation_transition::slide, aqr::tween{.duration = 100ms});
    arrange_navigation(view);
    manager.navigate(other_route{});
    aqr::flush_updates();
    const auto size = view.measure(1);
    CHECK(size.width == 200);
    CHECK(size.height == 120);
    CHECK(view.measure_width(1).max == 300);
    CHECK(view.measure_width(1).stretch == 0);
    CHECK(view.measure_height(200, 1).max == 180);
    CHECK(view.measure_height(200, 1).stretch == 0);
    aqr::advance_animations(navigation_t0);
    aqr::advance_animations(navigation_t0 + 100ms);
    aqr::flush_updates();
    const auto completed = view.measure(1);
    CHECK(completed.width == 40);
    CHECK(completed.height == 20);
}

TEST_CASE("navigation.transitions_keep_the_outgoing_page_in_layout_when_the_next_page_is_empty") {
    const aqr::navigation_manager manager(
        home_route{},
        [](home_route) { return aqr::draw(aqr::size{80, 60}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}); },
        [](other_route) { return aqr::element{}; }
    );
    const auto view = aqr::navigation(manager).transition(aqr::navigation_transition::slide, aqr::tween{.duration = 100ms});
    const auto root = aqr::column(view);
    arrange_navigation(root);
    manager.navigate(other_route{});
    aqr::flush_updates();
    CHECK(root.measure(1).width == 80);
    CHECK(root.measure(1).height == 60);
    aqr::advance_animations(navigation_t0);
    aqr::advance_animations(navigation_t0 + 100ms);
    aqr::flush_updates();
    CHECK(root.measure(1).width == 0);
    CHECK(root.measure(1).height == 0);
}
