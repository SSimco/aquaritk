#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;

struct todo_value {
    std::string title;
    bool done = false;

    bool operator==(const todo_value&) const = default;
};

struct tree_value {
    std::string name;
    aqr::list_model<tree_value> children{};
};

struct plain_value {
    std::string title;
};

struct model_item_node : aqr::detail::node {
    explicit model_item_node(int value) : value(value) {}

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

void arrange_model_list(const aqr::element& content) {
    const auto size = content.measure(1);
    content.arrange({0, 0, size.width, size.height});
}

void model_mouse(aqr::detail::mouse_dispatcher& input, const aqr::element& content, aqr::mouse_event_type type, aqr::point position) {
    input.dispatch(content, {.type = type, .position = position, .button = aqr::mouse_button::left});
}

TEST_CASE("list_model.model_construction_and_shared_handles") {
    aqr::list_model<int> empty;
    CHECK((empty.empty() && empty.size() == 0 && empty().empty()));

    const aqr::list_model model(std::vector{1, 2});
    static_assert(std::same_as<std::remove_cv_t<decltype(model)>, aqr::list_model<int>>);
    const auto copy = model;
    const auto first = model.at(0);
    CHECK(first.same_source(copy.at(0)));
    copy.set(0, 3);
    CHECK(model() == std::vector{3, 2});
    CHECK(aqr::list_model(std::vector{true, false})() == std::vector{true, false});
    model.update(1, [](int& value) { value += 4; });
    CHECK(copy() == std::vector{3, 6});
    CHECK(first.same_source(model.at(0)));
    CHECK(first() == 3);
    first.set(9);
    CHECK(copy() == std::vector{9, 6});
}

TEST_CASE("list_model.model_insert_erase_and_move") {
    const aqr::list_model<int> model;
    const auto first = model.push_back(1);
    const auto last = model.push_back(3);
    const auto middle = model.insert(1, 2);
    CHECK(model() == std::vector{1, 2, 3});
    CHECK(model.at(0).same_source(first));
    CHECK(model.at(1).same_source(middle));
    CHECK(model.at(2).same_source(last));

    model.move(0, 2);
    CHECK(model() == std::vector{2, 3, 1});
    CHECK(model.at(2).same_source(first));
    model.move(2, 0);
    model.move(1, 1);
    CHECK(model() == std::vector{1, 2, 3});
    model.erase(1);
    CHECK(model() == std::vector{1, 3});
    CHECK(model.at(1).same_source(last));
    middle.set(20);
    CHECK(model() == std::vector{1, 3});
    model.insert(model.size(), 4);
    CHECK(model() == std::vector{1, 3, 4});
    model.clear();
    CHECK((model.empty() && model().empty()));
    CHECK(first() == 1);
    CHECK(middle() == 20);
    CHECK(last() == 3);
}

TEST_CASE("list_model.model_bounds") {
    const aqr::list_model model(std::vector{1, 2});
    const auto first = model.at(0);
    CHECK_ABORTS(model.at(2));
    CHECK_ABORTS(model.set(2, 3));
    CHECK_ABORTS(model.update(2, [](int& value) { value = 3; }));
    CHECK_ABORTS(model.insert(3, 3));
    CHECK_ABORTS(model.erase(2));
    CHECK_ABORTS(model.move(0, 2));
    CHECK_ABORTS(model.move(2, 0));
    CHECK(model() == std::vector{1, 2});
    CHECK(model.at(0).same_source(first));

    model.clear();
    CHECK_ABORTS(model.erase(0));
    CHECK_ABORTS(model.move(0, 0));
    model.insert(0, 5);
    CHECK(model() == std::vector{5});
}

TEST_CASE("list_model.model_reactive_snapshots") {
    const aqr::list_model<todo_value> model(std::vector<todo_value>{{"First"}, {"Second"}});
    int snapshots = 0;
    int sizes = 0;
    std::size_t remaining = 0;
    std::size_t count = 0;
    aqr::effect summary([&] {
        ++snapshots;
        remaining = std::ranges::count(model(), false, &todo_value::done);
    });
    aqr::effect length([&] {
        ++sizes;
        count = model.size();
    });
    int listings = 0;
    std::vector<aqr::signal<todo_value>> items;
    aqr::effect listing([&] {
        ++listings;
        items = model.items();
    });
    CHECK(snapshots == 1);
    CHECK(sizes == 1);
    CHECK(remaining == 2);
    CHECK(count == 2);
    CHECK(listings == 1);
    CHECK(items.size() == 2);
    CHECK(items[0].same_source(model.at(0)));
    CHECK(items[1].same_source(model.at(1)));
    model.at(0).update([](todo_value& value) { value.done = true; });
    aqr::flush_updates();
    CHECK(snapshots == 2);
    CHECK(sizes == 1);
    CHECK(remaining == 1);
    CHECK(listings == 1);
    model.push_back({"Third"});
    aqr::flush_updates();
    CHECK(snapshots == 3);
    CHECK(sizes == 2);
    CHECK(remaining == 2);
    CHECK(count == 3);
    CHECK(listings == 2);
    CHECK(items.size() == 3);
    CHECK(items[2].same_source(model.at(2)));
    const auto removed = model.at(0);
    model.erase(0);
    aqr::flush_updates();
    CHECK(snapshots == 4);
    CHECK(sizes == 3);
    CHECK(remaining == 2);
    CHECK(count == 2);
    removed.update([](todo_value& value) { value.done = false; });
    aqr::flush_updates();
    CHECK(snapshots == 4);
    CHECK(sizes == 3);
}

TEST_CASE("list_model.model_list_lazy_mount_and_duplicates") {
    const aqr::list_model<plain_value> model(std::vector<plain_value>{{"Same"}, {"Same"}});
    int factories = 0;
    std::vector<aqr::signal<plain_value>> items;
    const auto content = aqr::each(model, [&](aqr::signal<plain_value> item) {
        ++factories;
        items.push_back(item);
        return aqr::label([item] { return item().title; });
    });
    CHECK(factories == 0);
    content.measure(1);
    CHECK(factories == 2);
    CHECK(!items[0].same_source(items[1]));
    CHECK(items[0].same_source(model.at(0)));
    CHECK(items[1].same_source(model.at(1)));
    model.set(0, {"Changed"});
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(content.describe() == "each[label(\"Changed\"), label(\"Same\")]");
}

TEST_CASE("list_model.model_list_item_writeback") {
    const aqr::list_model<todo_value> model(std::vector<todo_value>{{"First"}, {"Second"}});
    std::vector<aqr::signal<todo_value>> items;
    std::array<int, 2> reads{};
    int factories = 0;
    const auto content = aqr::each(model, [&](aqr::signal<todo_value> item) {
        const auto index = items.size();
        items.push_back(item);
        ++factories;
        return aqr::label([&, item, index] {
            ++reads[index];
            return std::format("{}:{}", item().title, item().done);
        });
    });
    content.measure(1);
    CHECK(reads == std::array{1, 1});
    items[0].update([](todo_value& value) { value.done = true; });
    aqr::flush_updates();
    CHECK(model()[0].done);
    CHECK(reads == std::array{2, 1});
    CHECK(factories == 2);
    model.update(1, [](todo_value& value) { value.title = "Renamed"; });
    aqr::flush_updates();
    CHECK(items[1]().title == "Renamed");
    CHECK(reads == std::array{2, 2});
    CHECK(factories == 2);
    CHECK(content.describe() == "each[label(\"First:true\"), label(\"Renamed:false\")]");
}

TEST_CASE("list_model.model_list_identity_and_mouse_capture") {
    const aqr::list_model model(std::vector{1, 2});
    std::map<int, std::shared_ptr<model_item_node>> nodes;
    int factories = 0;
    const auto content = aqr::each(model, [&](aqr::signal<int> item) {
        ++factories;
        const auto node = std::make_shared<model_item_node>(item());
        nodes.emplace(item(), node);
        return aqr::element(node);
    });
    arrange_model_list(content);
    const auto first = nodes.at(1);
    const auto second = nodes.at(2);
    aqr::detail::mouse_dispatcher input;
    model_mouse(input, content, aqr::mouse_event_type::press, {1, 1});
    model.move(0, 1);
    aqr::flush_updates();
    arrange_model_list(content);
    CHECK(content.hit_test({1, 1}) == second);
    CHECK(content.hit_test({1, 11}) == first);
    CHECK(first->mounts == 1);
    CHECK(first->unmounts == 0);
    model_mouse(input, content, aqr::mouse_event_type::release, {1, 11});
    CHECK(first->clicks == 1);
    CHECK(factories == 2);

    model.insert(0, 3);
    aqr::flush_updates();
    arrange_model_list(content);
    CHECK(content.hit_test({1, 21}) == first);
    CHECK(first->clicks == 1);
    CHECK(first->mounts == 1);
    CHECK(factories == 3);
    model_mouse(input, content, aqr::mouse_event_type::press, {1, 21});
    model.erase(2);
    aqr::flush_updates();
    arrange_model_list(content);
    model_mouse(input, content, aqr::mouse_event_type::release, {1, 21});
    CHECK(first->clicks == 1);
    CHECK(first->unmounts == 1);
}

TEST_CASE("list_model.model_list_new_identity_after_removal") {
    const aqr::list_model model(std::vector{1});
    std::vector<std::shared_ptr<model_item_node>> nodes;
    const auto content = aqr::each(model, [&](aqr::signal<int> item) {
        const auto node = std::make_shared<model_item_node>(item());
        nodes.push_back(node);
        return aqr::element(node);
    });
    arrange_model_list(content);
    model.erase(0);
    model.push_back(1);
    aqr::flush_updates();
    arrange_model_list(content);
    CHECK(nodes.size() == 2);
    CHECK(nodes[0] != nodes[1]);
    CHECK(nodes[0]->unmounts == 1);
    CHECK(nodes[1]->mounts == 1);
    model.clear();
    model.push_back(1);
    aqr::flush_updates();
    arrange_model_list(content);
    CHECK(nodes.size() == 3);
    CHECK(nodes[1] != nodes[2]);
    CHECK(nodes[1]->unmounts == 1);
    CHECK(nodes[2]->mounts == 1);
}

TEST_CASE("list_model.model_shared_lists") {
    const aqr::list_model model(std::vector{1, 2});
    int factories = 0;
    const auto factory = [&](aqr::signal<int> item) {
        ++factories;
        return aqr::label([item] { return std::to_string(item()); });
    };
    const auto first = aqr::each(model, factory);
    const auto second = aqr::each(model, factory);
    first.measure(1);
    second.measure(1);
    CHECK(factories == 4);
    model.set(0, 7);
    aqr::flush_updates();
    CHECK(first.describe() == second.describe());
    CHECK(first.describe() == "each[label(\"7\"), label(\"2\")]");
    CHECK(factories == 4);
    model.move(0, 1);
    aqr::flush_updates();
    CHECK(first.describe() == second.describe());
    CHECK(first.describe() == "each[label(\"2\"), label(\"7\")]");
    CHECK(factories == 4);
}

TEST_CASE("list_model.model_lifetime") {
    std::optional<aqr::signal<int>> retained;
    const aqr::element content = [&] {
        aqr::list_model model(std::vector{1});
        retained.emplace(model.at(0));
        return aqr::each(model, [](aqr::signal<int> item) {
            return aqr::label([item] { return std::to_string(item()); });
        });
    }();
    content.measure(1);
    retained->set(5);
    aqr::flush_updates();
    CHECK(content.describe() == "each[label(\"5\")]");
}

TEST_CASE("list_model.model_reentrant_factory") {
    const aqr::list_model model(std::vector{1});
    int factories = 0;
    const auto content = aqr::each(model, [&](aqr::signal<int> item) {
        ++factories;

        if (item() == 1) {
            model.push_back(2);
            aqr::flush_updates();
        }

        return aqr::label([item] { return std::to_string(item()); });
    });
    content.measure(1);
    CHECK(factories == 2);
    CHECK(content.describe() == "each[label(\"1\"), label(\"2\")]");
    model.set(0, 3);
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(content.describe() == "each[label(\"3\"), label(\"2\")]");
}

TEST_CASE("list_model.model_recursive_items") {
    const aqr::list_model<tree_value> roots;
    const auto root = roots.push_back({.name = "root"});
    const auto children = aqr::untracked(root).children;
    children.push_back({.name = "child"});
    CHECK(aqr::untracked(roots.at(0)).children.size() == 1);
    const auto content = aqr::each(children, [](aqr::signal<tree_value> item) {
        return aqr::label([item] { return item().name; });
    });
    content.measure(1);
    CHECK(content.describe() == "each[label(\"child\")]");
}

TEST_CASE("list_model.model_keys") {
    const aqr::list_model model(std::vector{1, 2, 3});
    const auto first = model.key_at(0);
    const auto second = model.key_at(1);
    CHECK(first != second);
    CHECK(first != aqr::model_key());
    CHECK(std::hash<aqr::model_key>{}(first) != std::hash<aqr::model_key>{}(second));

    model.move(0, 2);
    model.set(2, 10);
    CHECK(model.index_of(first) == 2);
    CHECK(model.key_at(2) == first);
    CHECK((model.find(first) && model.find(first)->same_source(model.at(2))));

    model.erase(2);
    CHECK(!model.index_of(first));
    CHECK(!model.find(first));
    model.push_back(1);
    CHECK(model.key_at(2) != first);
    CHECK(!model.index_of(aqr::model_key()));
    CHECK_ABORTS(model.key_at(3));
}
