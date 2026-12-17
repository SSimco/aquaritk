#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;

#include "widgets_helpers.hpp"

namespace {

struct dynamic_probe : aqr::detail::node {
    explicit dynamic_probe(int value = 0) : value(value) {}

    int value;
    int mounts = 0;
    int unmounts = 0;
    aqr::signal<int> local{0};
    std::function<void()> on_mount;
    std::function<void()> on_unmount;

    void inspect(aqr::diagnostics& into) const override { into.kind("probe").add("value", value); }
    aqr::size natural_size(float) override { return {10, 20}; }
    void paint(aqr::canvas&) const override {}

    void mount(const aqr::detail::mount_context& context) override {
        node::mount(context);
        ++mounts;

        if (on_mount) {
            on_mount();
        }
    }

    void unmount() override {
        ++unmounts;
        node::unmount();

        if (on_unmount) {
            on_unmount();
        }
    }
};

struct dynamic_key {
    explicit dynamic_key(int value) : value(value) {}
    int value;
    bool operator==(const dynamic_key&) const = default;
};

aqr::element dynamic_construct(aqr::signal<int> value) {
    return aqr::element(std::make_shared<dynamic_probe>(value()));
}

}

TEST_CASE("dynamic.lazy_and_batched") {
    aqr::signal value = 1;
    int factories = 0;
    const auto content = aqr::dynamic([&] {
        ++factories;
        return dynamic_construct(value);
    });
    CHECK(factories == 0);
    CHECK(content.describe() == "dynamic[empty]");
    CHECK(content.measure(1).height == 20);
    CHECK(factories == 1);
    content.measure(1);
    CHECK(factories == 1);
    value.set(2);
    value.set(3);
    CHECK(factories == 1);
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(content.describe() == "dynamic[probe(3)]");
}

TEST_CASE("dynamic.fixed_factory") {
    int factories = 0;
    const auto content = aqr::dynamic([&] {
        ++factories;
        return aqr::element(std::make_shared<dynamic_probe>());
    });
    content.measure(1);
    content.measure(1);
    aqr::flush_updates();
    CHECK(factories == 1);
}

TEST_CASE("dynamic.dependency_changes") {
    aqr::signal first = true;
    aqr::signal left = 1;
    aqr::signal right = 2;
    int factories = 0;
    const auto content = aqr::dynamic([&] {
        ++factories;
        return dynamic_construct(first() ? left : right);
    });
    content.measure(1);
    right.set(3);
    aqr::flush_updates();
    CHECK(factories == 1);
    first.set(false);
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(content.describe() == "dynamic[probe(3)]");
    left.set(4);
    aqr::flush_updates();
    CHECK(factories == 2);
    right.set(5);
    aqr::flush_updates();
    CHECK(factories == 3);
}

TEST_CASE("dynamic.nested_effects_and_untracked_reads") {
    aqr::signal text = 0;
    aqr::signal setup = 0;
    int factories = 0;
    int texts = 0;
    const auto content = aqr::dynamic([&] {
        ++factories;
        aqr::untracked([&] { CHECK(setup() >= 0); });
        return aqr::label([&] {
            ++texts;
            return std::to_string(text());
        });
    });
    content.measure(1);
    text.set(1);
    setup.set(1);
    aqr::flush_updates();
    CHECK(factories == 1);
    CHECK(texts == 2);
    CHECK(content.describe().contains("1"));
}

TEST_CASE("dynamic.key_sources_and_equal_keys") {
    aqr::signal source = 10;
    aqr::signal setup = 0;
    int keys = 0;
    int factories = 0;
    const auto content = aqr::dynamic([&] {
        ++keys;
        return dynamic_key(source() / 10); }, [&](const dynamic_key& key) {
        ++factories;
        CHECK(setup() >= 0);
        return aqr::element(std::make_shared<dynamic_probe>(key.value)); });
    CHECK(keys == 0);
    CHECK(factories == 0);
    content.measure(1);
    source.set(11);
    setup.set(1);
    aqr::flush_updates();
    CHECK(keys == 2);
    CHECK(factories == 1);
    source.set(20);
    aqr::flush_updates();
    CHECK(factories == 2);
    source.set(10);
    aqr::flush_updates();
    CHECK(factories == 3);
    CHECK(content.describe() == "dynamic[probe(1)]");

    const auto fixed = aqr::dynamic(dynamic_key(7), [](dynamic_key key) {
        return aqr::element(std::make_shared<dynamic_probe>(key.value));
    });
    fixed.measure(1);
    CHECK(fixed.describe() == "dynamic[probe(7)]");
}

TEST_CASE("dynamic.key_comparison_is_untracked") {
    struct key {
        int value;
        aqr::signal<int> comparison;
        bool operator==(const key& other) const {
            comparison();
            return value == other.value;
        }
    };
    aqr::signal comparison = 0;
    aqr::signal source = 0;
    int keys = 0;
    const auto content = aqr::dynamic([&] {
        ++keys;
        return key{source(), comparison}; }, [](const key& value) { return aqr::element(std::make_shared<dynamic_probe>(value.value)); });
    content.measure(1);
    source.set(1);
    aqr::flush_updates();
    CHECK(keys == 2);
    comparison.set(1);
    aqr::flush_updates();
    CHECK(keys == 2);
}

TEST_CASE("dynamic.local_and_shared_state") {
    enum class view { list,
                      icons,
                      grid };
    aqr::signal selected = view::list;
    aqr::signal shared = 0;
    std::shared_ptr<dynamic_probe> child;
    const auto content = aqr::dynamic(selected, [&](view value) {
        child = std::make_shared<dynamic_probe>(static_cast<int>(value));
        return aqr::element(child);
    });
    content.measure(1);
    const auto first = child;
    first->local.set(5);
    shared.set(7);
    selected.set(view::icons);
    aqr::flush_updates();
    CHECK(first->unmounts == 1);
    CHECK(child->local() == 0);
    selected.set(view::grid);
    aqr::flush_updates();
    CHECK(child->value == 2);
    selected.set(view::list);
    aqr::flush_updates();
    CHECK(child != first);
    CHECK(child->local() == 0);
    CHECK(shared() == 7);
}

TEST_CASE("dynamic.same_instance_preserves_focus") {
    for (bool keyed : {false, true}) {
        aqr::signal source = 0;
        const auto button = aqr::button("Kept");
        const auto content = keyed ? aqr::dynamic(source, [button](int) { return button; })
                                   : aqr::dynamic([source, button] {
                                         source();
                                         return button;
                                     });
        content.measure(1);
        content.arrange({0, 0, 100, 40});
        const auto node = node_of(button);
        node->focus();
        const auto generation = node->input_generation();
        source.set(1);
        aqr::flush_updates();
        CHECK(node->has_focus());
        CHECK(node->input_generation() == generation);
    }
}

TEST_CASE("dynamic.empty_content_and_layout") {
    aqr::signal visible = false;
    const auto child = aqr::element(std::make_shared<dynamic_probe>());
    const auto content = aqr::dynamic(visible, [child](bool shown) { return shown ? child : aqr::element{}; });
    const auto root = aqr::column(aqr::element(std::make_shared<dynamic_probe>()), content).spacing(8);
    CHECK(root.measure(1).height == 20);
    CHECK(!content.hit_test({1, 1}));
    visible.set(true);
    aqr::flush_updates();
    CHECK(root.measure(1).height == 48);
    root.arrange({0, 0, 10, 48});
    CHECK(node_of(child)->bounds().y == 28);
    visible.set(false);
    aqr::flush_updates();
    CHECK(root.measure(1).height == 20);
}

TEST_CASE("dynamic.fragment_layout") {
    const auto content = aqr::dynamic([] {
        return aqr::each(std::vector{1, 2}, [](int value) { return value; }, [](aqr::signal<int>) { return aqr::element(std::make_shared<dynamic_probe>()); });
    });
    const auto root = aqr::row(content).spacing(8);
    const auto size = root.measure(1);
    CHECK(size.width == 28);
    CHECK(size.height == 20);
}

TEST_CASE("dynamic.inherited_context_and_retained_child") {
    aqr::signal source = aqr::light_theme();
    aqr::signal key = 0;
    aqr::signal text = 0;
    int factories = 0;
    int styles = 0;
    const auto retained = aqr::label([text] { return std::to_string(text()); }).style([&]() {
        const auto theme = aqr::current_theme();
        ++styles;
        return aqr::resolve_style(aqr::label_style{}, theme);
    });
    const auto content = aqr::dynamic(key, [&](int value) -> aqr::element {
        ++factories;
        return value == 0 ? aqr::element(retained) : aqr::element{};
    });
    aqr::detail::element_access::mount(content, source);
    CHECK(styles == 1);
    source.update([](aqr::theme& theme) { theme.font_size += 1; });
    aqr::flush_updates();
    CHECK(styles == 2);
    CHECK(factories == 1);
    key.set(1);
    aqr::flush_updates();
    const auto updates = aqr::detail::element_access::updates(content);
    updates->needs_layout = false;
    updates->needs_paint = false;
    text.set(1);
    source.update([](aqr::theme& theme) { theme.font_size += 1; });
    aqr::flush_updates();
    CHECK(retained.text() == "1");
    CHECK(styles == 2);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
}

TEST_CASE("dynamic.removal_cancels_input") {
    aqr::signal visible = true;
    int clicks = 0;
    const auto retained = aqr::button("Removed").on_click([&] { ++clicks; });
    const auto content = aqr::dynamic(visible, [retained](bool shown) -> aqr::element { return shown ? aqr::element(retained) : aqr::element{}; });
    content.measure(1);
    content.arrange({0, 0, 100, 40});
    node_of(retained)->focus();
    aqr::detail::mouse_dispatcher input;
    mouse(input, content, aqr::mouse_event_type::press, {20, 20}, aqr::mouse_button::left);
    visible.set(false);
    aqr::flush_updates();
    CHECK(!node_of(retained)->has_focus());
    mouse(input, content, aqr::mouse_event_type::release, {20, 20}, aqr::mouse_button::left);
    CHECK(clicks == 0);
    visible.set(true);
    aqr::flush_updates();
    content.measure(1);
    content.arrange({0, 0, 100, 40});
    mouse(input, content, aqr::mouse_event_type::release, {20, 20}, aqr::mouse_button::left);
    CHECK(clicks == 0);
    click_at(input, content, {20, 20});
    CHECK(clicks == 1);
}

TEST_CASE("dynamic.unmount_and_remount") {
    for (bool keyed : {false, true}) {
        aqr::signal source = 0;
        int factories = 0;
        const auto make = [&] {
            ++factories;
            return aqr::element(std::make_shared<dynamic_probe>(source()));
        };
        const auto content = keyed ? aqr::dynamic(source, [&](int) { return make(); }) : aqr::dynamic(make);
        content.measure(1);
        aqr::detail::element_access::unmount(content);
        source.update([](int&) {});
        aqr::flush_updates();
        CHECK(factories == 1);
        content.measure(1);
        CHECK(factories == (keyed ? 1 : 2));
        aqr::detail::element_access::unmount(content);
        source.set(1);
        aqr::flush_updates();
        const auto before = factories;
        content.measure(1);
        CHECK(factories == before + 1);
        CHECK(content.describe() == "dynamic[probe(1)]");
    }
}

TEST_CASE("dynamic.destruction_cancels_queued_effect") {
    aqr::signal source = 0;
    int factories = 0;
    std::weak_ptr<dynamic_probe> child;
    {
        const auto content = aqr::dynamic([&] {
            ++factories;
            auto next = std::make_shared<dynamic_probe>(source());
            child = next;
            return aqr::element(next);
        });
        content.measure(1);
        source.set(1);
    }
    aqr::flush_updates();
    CHECK(factories == 1);
    CHECK(child.expired());
}

TEST_CASE("dynamic.reentrant_initial_mount") {
    aqr::signal theme = aqr::dark_theme();
    int factories = 0;
    std::optional<aqr::dynamic> content;
    content.emplace(aqr::dynamic([&] {
        ++factories;
        aqr::detail::element_access::mount(*content, theme);
        return aqr::element(std::make_shared<dynamic_probe>());
    }));
    content->measure(1);
    CHECK(factories == 1);
    CHECK(content->describe() == "dynamic[probe(0)]");
}

TEST_CASE("dynamic.unmount_rejects_factory_result") {
    for (bool keyed : {false, true}) {
        bool remove = true;
        std::optional<aqr::dynamic> content;
        int factories = 0;
        const auto factory = [&] {
            ++factories;

            if (std::exchange(remove, false)) {
                aqr::detail::element_access::unmount(*content);
            }

            return aqr::element(std::make_shared<dynamic_probe>());
        };
        content.emplace(keyed ? aqr::dynamic(0, [&](int) { return factory(); }) : aqr::dynamic(factory));
        content->measure(1);
        CHECK(content->describe() == "dynamic[empty]");
        content->measure(1);
        CHECK(factories == 2);
        CHECK(content->describe() == "dynamic[probe(0)]");
    }
}

TEST_CASE("dynamic.reentrant_factory_update") {
    aqr::signal key = 0;
    int factories = 0;
    const auto content = aqr::dynamic(key, [&](int value) {
        ++factories;

        if (value == 1) {
            key.set(2);
            aqr::flush_updates();
        }

        return aqr::element(std::make_shared<dynamic_probe>(value));
    });
    content.measure(1);
    key.set(1);
    aqr::flush_updates();
    CHECK(factories == 3);
    CHECK(content.describe() == "dynamic[probe(2)]");
    key.update([](int&) {});
    aqr::flush_updates();
    CHECK(factories == 3);
}

TEST_CASE("dynamic.owner_removed_in_factory") {
    aqr::signal source = 0;
    std::optional<aqr::dynamic> content;
    content.emplace(aqr::dynamic([&] {
        const auto value = source();

        if (value == 1) {
            content.reset();
        }

        return aqr::element(std::make_shared<dynamic_probe>(value));
    }));
    content->measure(1);
    const std::weak_ptr<aqr::detail::node> node = node_of(*content);
    source.set(1);
    aqr::flush_updates();
    CHECK(!content);
    CHECK(node.expired());
}

TEST_CASE("dynamic.factory_callback_aborts") {
    for (bool keyed : {false, true}) {
        aqr::signal source = 0;
        bool fail = true;
        const auto factory = [&] {
            const auto value = source();

            if (fail) {
                throw std::runtime_error("Dynamic factory callback");
            }

            return aqr::element(std::make_shared<dynamic_probe>(value));
        };
        const auto content = keyed ? aqr::dynamic(source, [&](int) { return factory(); }) : aqr::dynamic(factory);
        CHECK_ABORTS(content.measure(1));

        fail = false;
        content.measure(1);
        CHECK(content.describe() == "dynamic[probe(0)]");
        fail = true;
        source.set(1);
        CHECK_ABORTS(aqr::flush_updates());
    }
}

TEST_CASE("dynamic.reentrant_unmount_and_remount") {
    for (bool keyed : {false, true}) {
        aqr::signal theme = aqr::light_theme();
        bool restart = true;
        int factories = 0;
        std::optional<aqr::dynamic> content;
        const auto factory = [&] {
            ++factories;

            if (std::exchange(restart, false)) {
                aqr::detail::element_access::unmount(*content);
                aqr::detail::element_access::mount(*content, theme);
            }

            return aqr::element(std::make_shared<dynamic_probe>(factories));
        };
        content.emplace(keyed ? aqr::dynamic(0, [&](int) { return factory(); }) : aqr::dynamic(factory));
        content->measure(1);
        CHECK(factories == 2);
        CHECK(content->describe() == "dynamic[probe(2)]");
    }
}

TEST_CASE("dynamic.mount_callbacks_are_untracked") {
    aqr::signal mount_value = 0;
    aqr::signal source = 0;
    int factories = 0;
    const auto content = aqr::dynamic([&] {
        ++factories;
        auto child = std::make_shared<dynamic_probe>(source());
        child->on_mount = [&] { mount_value(); };
        child->on_unmount = [&] { mount_value(); };
        return aqr::element(child);
    });
    content.measure(1);
    source.set(1);
    aqr::flush_updates();
    CHECK(factories == 2);
    mount_value.set(1);
    aqr::flush_updates();
    CHECK(factories == 2);
}

TEST_CASE("dynamic.reentrant_child_removal") {
    aqr::signal source = 0;
    std::vector<std::shared_ptr<dynamic_probe>> children;
    const auto content = aqr::dynamic(source, [&](int value) {
        auto child = std::make_shared<dynamic_probe>(value);

        if (value == 0) {
            child->on_unmount = [source] {
                source.set(2);
                aqr::flush_updates();
            };
        }

        children.push_back(child);
        return aqr::element(child);
    });
    content.measure(1);
    source.set(1);
    aqr::flush_updates();
    REQUIRE(children.size() == 3);
    CHECK(content.describe() == "dynamic[probe(2)]");
    CHECK(children[1]->mounts == 0);
    CHECK(children[2]->mounts == 1);
}

TEST_CASE("dynamic.factory_outlives_child_cleanup") {
    for (int kind : {0, 1, 2}) {
        bool alive_during_cleanup = false;
        std::weak_ptr<int> lifetime;
        const auto make = [&]() -> aqr::element {
            const auto factory = [resource = std::make_shared<int>(0), &lifetime, &alive_during_cleanup] {
                lifetime = resource;
                auto child = std::make_shared<dynamic_probe>();
                child->on_unmount = [&] { alive_during_cleanup = !lifetime.expired(); };
                return aqr::element(child);
            };

            if (kind == 0) {
                return aqr::dynamic(factory);
            }

            if (kind == 1) {
                return aqr::dynamic(0, [factory](int) { return factory(); });
            }

            return aqr::when(true, factory);
        };
        {
            const auto content = make();
            content.measure(1);
        }
        CHECK(alive_during_cleanup);
        CHECK(lifetime.expired());
    }
}
