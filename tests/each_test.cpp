#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;

struct item_value {
    int id;
    std::string text;

    bool operator==(const item_value&) const = default;
};

struct item_node : aqr::detail::node {
    explicit item_node(int value) : value(value) {}

    int value;
    int clicks = 0;
    int mounts = 0;
    int unmounts = 0;
    bool pressed = false;

    void inspect(aqr::diagnostics& into) const override { into.kind("item").add("value", value); }
    aqr::size natural_size(float) override { return {10, 10}; }
    void paint(aqr::canvas&) const override {}

    void mount(const aqr::detail::mount_context& context) override {
        ++mounts;
        node::mount(context);
    }

    void unmount() override {
        ++unmounts;
        node::unmount();
    }

    bool on_mouse(const aqr::mouse_event& event) override {
        if (event.type == aqr::mouse_event_type::press && event.button == aqr::mouse_button::left) {
            pressed = true;
            return true;
        }

        if (event.type == aqr::mouse_event_type::cancel) {
            return std::exchange(pressed, false);
        }

        if (event.type == aqr::mouse_event_type::release && event.button == aqr::mouse_button::left) {
            if (std::exchange(pressed, false) && contains(event.position)) {
                ++clicks;
            }

            return true;
        }

        return false;
    }
};

struct mount_callback_node : item_node {
    using item_node::item_node;

    aqr::element content;
    std::function<void()> on_mount;

    void mount(const aqr::detail::mount_context& context) override {
        item_node::mount(context);
        aqr::detail::element_access::mount(content, context);

        if (on_mount) {
            on_mount();
        }
    }

    void unmount() override {
        aqr::detail::element_access::unmount(content);
        item_node::unmount();
    }
};

void arrange(const aqr::element& content) {
    const auto size = content.measure(1);
    content.arrange({0, 0, size.width, size.height});
}

void each_mouse(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::mouse_event_type type, aqr::point position) {
    input.dispatch(root, {.type = type, .position = position, .button = aqr::mouse_button::left});
}

TEST_CASE("each.each_sources_and_lazy_mount") {
    int factories = 0;
    const auto content =
        aqr::each(
            std::vector{1, 2},
            [](int value) { return value; },
            [&](aqr::signal<int> item) {
                ++factories;
                return aqr::element(std::make_shared<item_node>(item()));
            }
        );
    CHECK(factories == 0);
    CHECK(content.describe() == "each[]");
    CHECK(factories == 0);
    const auto size = content.measure(1);
    CHECK(size.width == 10);
    CHECK(size.height == 20);
    CHECK(factories == 2);
    CHECK(content.describe() == "each[item(1), item(2)]");
    content.measure(1);
    CHECK(factories == 2);

    aqr::signal values = std::vector{3, 4};
    const auto filtered = aqr::each(
        [values] { return values() | std::views::filter([](int value) { return value % 2 == 0; }); },
        [](int value) { return value; },
        [](aqr::signal<int> item) { return aqr::element(std::make_shared<item_node>(item())); }
    );
    filtered.measure(1);
    CHECK(filtered.describe() == "each[item(4)]");
    values.set({4, 6, 7});
    aqr::flush_updates();
    CHECK(filtered.describe() == "each[item(4), item(6)]");

    const auto flags = aqr::each(
        std::vector{true, false}, [](bool value) { return value; }, [](aqr::signal<bool> item) { return aqr::element(std::make_shared<item_node>(item())); }
    );
    flags.measure(1);
    CHECK(flags.describe() == "each[item(1), item(0)]");
}

TEST_CASE("each.each_item_updates") {
    aqr::signal values = std::vector<item_value>{{1, "First"}, {2, "Second"}};
    int factories = 0;
    std::map<int, aqr::label> labels;
    std::map<int, int> text_reads;
    const auto content = aqr::each(
        values,
        [](const item_value& value) { return value.id; },
        [&](aqr::signal<item_value> item) {
            ++factories;
            const int id = item().id;
            const auto label = aqr::label([&, item, id] {
                ++text_reads[id];
                return item().text;
            });
            labels.emplace(id, label);
            return label;
        }
    );
    content.measure(1);
    CHECK(factories == 2);
    CHECK(text_reads[1] == 1);
    CHECK(text_reads[2] == 1);
    values.set({{1, "Changed"}, {2, "Second"}});
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(labels.at(1).text() == "Changed");
    CHECK(labels.at(2).text() == "Second");
    CHECK(text_reads[1] == 2);
    CHECK(text_reads[2] == 1);
    values.set({{2, "Second"}, {1, "Changed"}});
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(content.describe() == "each[label(\"Second\"), label(\"Changed\")]");
    CHECK(text_reads[1] == 2);
    CHECK(text_reads[2] == 1);
}

TEST_CASE("each.each_identity_and_capture") {
    aqr::signal values = std::vector{1, 2};
    std::map<int, std::shared_ptr<item_node>> nodes;
    std::map<int, int> factories;
    const auto content =
        aqr::each(
            values,
            [](int value) { return value; },
            [&](aqr::signal<int> item) {
                ++factories[item()];
                const auto node = std::make_shared<item_node>(item());
                nodes.insert_or_assign(item(), node);
                return aqr::element(node);
            }
        );
    arrange(content);
    const auto first = nodes.at(1);
    const auto second = nodes.at(2);
    const auto generation = first->input_generation();
    const auto mounts = first->mounts;
    aqr::detail::mouse_dispatcher input;
    each_mouse(input, content, aqr::mouse_event_type::press, {1, 1});
    values.set({2, 1});
    aqr::flush_updates();
    arrange(content);
    CHECK(content.hit_test({1, 1}) == second);
    CHECK(content.hit_test({1, 19}) == first);
    CHECK(first->input_generation() == generation);
    CHECK(first->unmounts == 0);
    CHECK(first->mounts == mounts);
    each_mouse(input, content, aqr::mouse_event_type::release, {1, 19});
    CHECK(first->clicks == 1);
    CHECK(factories[1] == 1);
    CHECK(factories[2] == 1);

    each_mouse(input, content, aqr::mouse_event_type::press, {1, 19});
    values.set({2, 3});
    aqr::flush_updates();
    arrange(content);
    CHECK(first->input_generation() != generation);
    CHECK(first->unmounts == 1);
    each_mouse(input, content, aqr::mouse_event_type::release, {1, 19});
    CHECK(first->clicks == 1);
    CHECK(nodes.at(3)->clicks == 0);
    CHECK(second->unmounts == 0);

    values.set({1, 2});
    aqr::flush_updates();
    arrange(content);
    CHECK(nodes.at(1) != first);
    CHECK(nodes.at(1)->clicks == 0);
    CHECK(factories[1] == 2);
    CHECK(factories[2] == 1);
    CHECK(factories[3] == 1);
}

TEST_CASE("each.each_dependencies") {
    aqr::signal values = std::vector{1};
    aqr::signal key_dependency = 0;
    aqr::signal factory_dependency = 0;
    aqr::signal text_dependency = 0;
    int reads = 0;
    int keys = 0;
    int factories = 0;
    const auto content = aqr::each(
        [&] {
            ++reads;
            return values();
        },
        [&](int value) {
            ++keys;
            key_dependency();
            return value;
        },
        [&](aqr::signal<int> item) {
            ++factories;
            factory_dependency();
            return aqr::label([&, item] { return std::format("{}:{}", item(), text_dependency()); });
        }
    );
    content.measure(1);
    CHECK(reads == 1);
    CHECK(keys == 1);
    CHECK(factories == 1);
    key_dependency.set(1);
    factory_dependency.set(1);
    text_dependency.set(1);
    aqr::flush_updates();
    CHECK(reads == 1);
    CHECK(keys == 1);
    CHECK(factories == 1);
    CHECK(content.describe() == "each[label(\"1:1\")]");
    values.update([](auto& items) { items.push_back(2); });
    aqr::flush_updates();
    CHECK(reads == 2);
    CHECK(keys == 3);
    CHECK(factories == 2);
}

TEST_CASE("each.each_spacing_and_empty_layout") {
    aqr::signal values = std::vector<int>{};
    aqr::signal spacing = 4.0f;
    const auto content =
        aqr::each(
            values,
            [](int value) { return value; },
            [](aqr::signal<int> item) { return aqr::element(std::make_shared<item_node>(item())); }
        );
    const auto first = aqr::element(std::make_shared<item_node>(0));
    const auto last = aqr::element(std::make_shared<item_node>(3));
    const auto parent = aqr::column(first, content, last).spacing(spacing);
    CHECK(parent.measure(1).height == 24);
    values.set({1, 2});
    aqr::flush_updates();
    CHECK(parent.measure(1).height == 52);
    CHECK(parent.describe() == "column(4)[item(0), each[item(1), item(2)], item(3)]");
    spacing.set(2);
    aqr::flush_updates();
    CHECK(parent.measure(1).height == 46);
    parent.arrange({0, 0, 10, 46});
    CHECK(parent.hit_test({1, 37}) == aqr::detail::element_access::node_of(last));
    values.set({});
    aqr::flush_updates();
    CHECK(parent.measure(1).height == 22);
    CHECK(content.measure(1).width == 0);
    CHECK(content.measure(1).height == 0);
    CHECK(!content.hit_test({1, 1}));

    const auto empty_children = aqr::each(
        std::vector{1, 2},
        [](int value) { return value; },
        [](aqr::signal<int>) { return aqr::element{}; }
    );
    CHECK(aqr::column(first, empty_children, last).spacing(4).measure(1).height == 24);
}

TEST_CASE("each.each_duplicate_keys") {
    aqr::signal values = std::vector<item_value>{{1, "First"}, {2, "Second"}};
    int factories = 0;
    const auto content = aqr::each(
        values,
        [](const item_value& value) { return value.id; },
        [&](aqr::signal<item_value> item) {
            ++factories;
            return aqr::label([item] { return item().text; });
        }
    );
    content.measure(1);
    const auto before = content.describe();
    values.set({{1, "Changed"}, {3, "New"}, {3, "Duplicate"}});
    CHECK_ABORTS(aqr::flush_updates());
    CHECK(factories == 2);
    CHECK(content.describe() == before);
    values.set({{2, "Second"}, {1, "Changed"}});
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(content.describe() == "each[label(\"Second\"), label(\"Changed\")]");

    int initial_factories = 0;
    const auto invalid = aqr::each(
        std::vector{1, 1},
        [](int value) { return value; },
        [&](aqr::signal<int>) {
            ++initial_factories;
            return aqr::label("Invalid");
        }
    );
    CHECK_ABORTS(invalid.measure(1));
    CHECK(initial_factories == 0);
}

TEST_CASE("each.each_theme_and_detached_updates") {
    aqr::signal values = std::vector{1};
    aqr::signal text = 0;
    aqr::signal theme = aqr::light_theme();
    int styles = 0;
    float font_size = 0;
    std::optional<aqr::label> retained;
    const auto content = aqr::each(
        values,
        [](int value) { return value; },
        [&](aqr::signal<int> item) {
            retained.emplace(aqr::label([item, text] { return std::format("{}:{}", item(), text()); }).style([&]() {
                const auto source = aqr::current_theme();
                ++styles;
                font_size = source.font_size;
                return aqr::resolve_style(aqr::label_style{}, source);
            }));
            return *retained;
        }
    );
    const auto shown = aqr::window(content).theme(theme);
    aqr::glyph_atlas atlas;
    const auto paint = [&] {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, shown.size(), frame);
    };
    paint();
    CHECK(styles == 1);
    CHECK(font_size == theme().font_size);
    theme.update([](auto& source) { source.font_size = 27; });
    aqr::flush_updates();
    CHECK(styles == 2);
    CHECK(font_size == 27);
    values.set({});
    aqr::flush_updates();
    paint();
    const auto updates = aqr::detail::element_access::updates(content);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    text.set(1);
    theme.update([](auto& source) { source.font_size = 31; });
    aqr::flush_updates();
    CHECK(retained->text() == "1:1");
    CHECK(styles == 2);
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    values.set({2});
    aqr::flush_updates();
    CHECK(styles == 3);
    CHECK(font_size == 31);
}

TEST_CASE("each.each_unmount_and_remount") {
    aqr::signal values = std::vector{1};
    aqr::signal theme = aqr::light_theme();
    int reads = 0;
    int factories = 0;
    std::map<int, std::shared_ptr<item_node>> nodes;
    const auto content = aqr::each(
        [&] {
            ++reads;
            return values();
        },
        [](int value) { return value; },
        [&](aqr::signal<int> item) {
            ++factories;
            const auto node = std::make_shared<item_node>(item());
            nodes.emplace(item(), node);
            return aqr::element(node);
        }
    );
    aqr::detail::element_access::mount(content, theme);
    CHECK(reads == 1);
    CHECK(factories == 1);
    aqr::detail::element_access::unmount(content);
    CHECK(nodes.at(1)->unmounts == 1);
    values.set({1, 2});
    aqr::flush_updates();
    CHECK(reads == 1);
    CHECK(factories == 1);
    aqr::detail::element_access::mount(content, theme);
    CHECK(reads == 2);
    CHECK(factories == 2);
    CHECK(nodes.at(1)->mounts == 2);
    CHECK(nodes.at(2)->mounts == 1);
}

TEST_CASE("each.each_lifetime") {
    aqr::signal values = std::vector{1, 2};
    int reads = 0;
    std::map<int, std::weak_ptr<item_node>> nodes;
    {
        const auto content = aqr::each(
            [&] {
                ++reads;
                return values();
            },
            [](int value) { return value; },
            [&](aqr::signal<int> item) {
                const auto node = std::make_shared<item_node>(item());
                nodes[item()] = node;
                return aqr::element(node);
            }
        );
        content.measure(1);
        CHECK(!nodes.at(1).expired());
        CHECK(!nodes.at(2).expired());
        values.set({2});
        aqr::flush_updates();
        CHECK(nodes.at(1).expired());
        CHECK(!nodes.at(2).expired());
        values.set({2, 3});
    }
    CHECK(nodes.at(2).expired());
    aqr::flush_updates();
    CHECK(reads == 2);
}

TEST_CASE("each.factory_callback_aborts") {
    aqr::signal values = std::vector{1};
    const auto content = aqr::each(values, std::identity{}, [](aqr::signal<int> item) {
        if (item() == 3) {
            throw std::runtime_error("Item factory callback");
        }

        return aqr::element(std::make_shared<item_node>(item()));
    });
    content.measure(1);
    values.set({2, 3});
    CHECK_ABORTS(aqr::flush_updates());
}

TEST_CASE("each.each_initial_duplicate_keys") {
    aqr::signal values = std::vector{1, 1};
    int factories = 0;
    const auto content = aqr::each(
        values,
        [](int value) { return value; },
        [&](aqr::signal<int> item) {
            ++factories;
            return aqr::element(std::make_shared<item_node>(item()));
        }
    );
    CHECK_ABORTS(content.measure(1));
    CHECK(factories == 0);
    values.set({1, 2});
    arrange(content);
    CHECK(factories == 2);
    CHECK(content.describe() == "each[item(1), item(2)]");
}

TEST_CASE("each.each_reentrant_source_updates") {
    aqr::signal values = std::vector{1};
    std::map<int, int> factories;
    const auto content = aqr::each(
        values,
        [](int value) { return value; },
        [&](aqr::signal<int> item) {
            const int value = item();
            ++factories[value];

            if (value == 1) {
                values.set({1, 2});
            }

            if (value == 3) {
                values.set({4});
            }

            aqr::flush_updates();
            return aqr::element(std::make_shared<item_node>(value));
        }
    );
    arrange(content);
    CHECK(content.describe() == "each[item(1), item(2)]");
    CHECK(factories[1] == 1);
    CHECK(factories[2] == 1);
    values.set({1, 2, 3});
    aqr::flush_updates();
    CHECK(content.describe() == "each[item(4)]");
    CHECK(factories[1] == 1);
    CHECK(factories[2] == 1);
    CHECK(factories[3] == 1);
    CHECK(factories[4] == 1);
}

TEST_CASE("each.each_reentrant_key_updates") {
    aqr::signal values = std::vector{1};
    const auto content = aqr::each(
        values,
        [values](int value) {
            if (value == 1) {
                values.set({2});
            }

            if (value == 3) {
                values.set({4});
            }

            aqr::flush_updates();
            return value;
        },
        [](aqr::signal<int> item) {
            return aqr::element(std::make_shared<item_node>(item()));
        }
    );
    arrange(content);
    CHECK(content.describe() == "each[item(2)]");
    values.set({3});
    aqr::flush_updates();
    CHECK(content.describe() == "each[item(4)]");
    values.set({2, 4});
    aqr::flush_updates();
    CHECK(content.describe() == "each[item(2), item(4)]");
}

TEST_CASE("each.each_factory_unmounts_list") {
    aqr::signal values = std::vector{1};
    std::optional<aqr::element> exposed;
    std::weak_ptr<item_node> discarded;
    int factories = 0;
    bool remove = true;
    const auto content = aqr::each(
        values,
        [](int value) { return value; },
        [&](aqr::signal<int> item) {
            ++factories;
            const auto child = std::make_shared<item_node>(item());

            if (remove) {
                discarded = child;
                aqr::detail::element_access::unmount(*exposed);
            }

            return aqr::element(child);
        }
    );
    exposed.emplace(content);
    const auto size = content.measure(1);
    CHECK(size.width == 0);
    CHECK(size.height == 0);
    CHECK(discarded.expired());
    values.set({2});
    aqr::flush_updates();
    CHECK(factories == 1);
    remove = false;
    arrange(content);
    CHECK(factories == 2);
    CHECK(content.describe() == "each[item(2)]");
}

TEST_CASE("each.each_reentrant_theme_mount") {
    aqr::theme dark = aqr::dark_theme();
    dark.font_size = 27;
    aqr::signal theme = dark;
    std::optional<aqr::element> exposed;
    int factories = 0;
    int styles = 0;
    float font_size = 0;
    const auto content = aqr::each(
        std::vector{1},
        [](int value) { return value; },
        [&](aqr::signal<int>) {
            ++factories;
            aqr::detail::element_access::mount(*exposed, theme);
            return aqr::label("Mounted").style([&]() {
                const auto source = aqr::current_theme();
                ++styles;
                font_size = source.font_size;
                return aqr::resolve_style(aqr::label_style{}, source);
            });
        }
    );
    exposed.emplace(content);
    content.measure(1);
    CHECK(factories == 1);
    CHECK(styles == 1);
    CHECK(font_size == 27);
    content.measure(1);
    CHECK(factories == 1);
    CHECK(styles == 1);
    theme.update([](auto& source) { source.font_size = 31; });
    aqr::flush_updates();
    CHECK(factories == 1);
    CHECK(styles == 2);
    CHECK(font_size == 31);
}

TEST_CASE("each.each_mount_removes_later_child") {
    aqr::signal values = std::vector{1, 2, 4};
    std::map<int, std::shared_ptr<mount_callback_node>> nodes;
    bool changed = false;
    const auto content = aqr::each(
        values,
        [](int value) { return value; },
        [&](aqr::signal<int> item) {
            const int value = item();
            const auto child = std::make_shared<mount_callback_node>(value);
            nodes.emplace(value, child);

            if (value == 1) {
                child->on_mount = [&] {
                    if (std::exchange(changed, true)) {
                        return;
                    }

                    values.set({1, 3, 4});
                    aqr::flush_updates();
                };
            }

            return aqr::element(child);
        }
    );
    arrange(content);
    CHECK(content.describe() == "each[item(1), item(3), item(4)]");
    CHECK(nodes.at(1)->mounts == 1);
    CHECK(nodes.at(2)->mounts == 0);
    CHECK(nodes.at(3)->mounts == 1);
    CHECK(nodes.at(4)->mounts == 1);
    CHECK(content.hit_test({1, 11}) == nodes.at(3));
    CHECK(content.hit_test({1, 21}) == nodes.at(4));
}

TEST_CASE("each.each_mount_replaces_theme_context") {
    aqr::theme old_theme = aqr::light_theme();
    old_theme.font_size = 19;
    aqr::theme new_theme = aqr::dark_theme();
    new_theme.font_size = 31;
    aqr::signal old_source = old_theme;
    aqr::signal new_source = new_theme;
    std::optional<aqr::element> exposed;
    std::map<int, std::vector<float>> styles;
    bool changed = false;
    const auto content = aqr::each(
        std::vector{1, 2, 3},
        [](int value) { return value; },
        [&](aqr::signal<int> item) -> aqr::element {
            const int value = item();
            const auto label = aqr::label(std::to_string(value)).style([&, value]() {
                const auto source = aqr::current_theme();
                styles[value].push_back(source.font_size);
                return aqr::resolve_style(aqr::label_style{}, source);
            });

            if (value != 1) {
                return label;
            }

            const auto first = std::make_shared<mount_callback_node>(value);
            first->content = label;
            first->on_mount = [&] {
                if (std::exchange(changed, true)) {
                    return;
                }

                aqr::detail::element_access::mount(*exposed, new_source);
            };
            return aqr::element(first);
        }
    );
    exposed.emplace(content);
    aqr::detail::element_access::mount(content, old_source);
    CHECK(styles[1] == std::vector<float>{19, 31});
    CHECK(styles[2] == std::vector<float>{31});
    CHECK(styles[3] == std::vector<float>{31});
    old_source.update([](auto& source) { source.font_size = 23; });
    aqr::flush_updates();
    CHECK(styles[1] == std::vector<float>{19, 31});
    CHECK(styles[2] == std::vector<float>{31});
    CHECK(styles[3] == std::vector<float>{31});
    new_source.update([](auto& source) { source.font_size = 37; });
    aqr::flush_updates();
    CHECK(styles[1] == std::vector<float>{19, 31, 37});
    CHECK(styles[2] == std::vector<float>{31, 37});
    CHECK(styles[3] == std::vector<float>{31, 37});
}
