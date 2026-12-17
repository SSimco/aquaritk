#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
#include "widgets_helpers.hpp"

struct row_node : aqr::detail::node {
    row_node(int value, float height) : value(value), height(height) {}

    int value;
    float height;
    bool control = true;
    int measures = 0;
    int mounts = 0;
    int unmounts = 0;

    void inspect(aqr::diagnostics& into) const override { into.kind("row").add("value", value); }

    aqr::size natural_size(float) override {
        ++measures;
        return {10, height};
    }

    void paint(aqr::canvas&) const override {}
    bool accepts_focus() const override { return control; }

    void mount(const aqr::detail::mount_context& context) override {
        ++mounts;
        node::mount(context);
    }

    void unmount() override {
        ++unmounts;
        node::unmount();
    }

    void resize(float next) {
        height = next;
        invalidate_layout();
    }
};

struct list_counting_node : aqr::detail::node {
    int measures = 0;

    void inspect(aqr::diagnostics& into) const override { into.kind("counting"); }

    aqr::size natural_size(float) override {
        ++measures;
        return {10, 10};
    }

    void paint(aqr::canvas&) const override {}
};

struct rows {
    std::map<int, std::shared_ptr<row_node>> nodes;
    std::map<int, int> factories;

    std::function<float(int)> height = [](int) { return 10.0f; };
    std::function<bool(int)> control = [](int) { return true; };

    auto factory() {
        return [this](aqr::signal<int> item) {
            ++factories[item()];
            const auto node = std::make_shared<row_node>(item(), height(item()));
            node->control = control(item());
            nodes.insert_or_assign(item(), node);
            return aqr::element(node);
        };
    }

    int total_factories() const {
        return std::ranges::fold_left(factories | std::views::values, 0, std::plus{});
    }
};

void list_layout(const aqr::element& content, float width, float height) {
    content.measure(1);
    content.arrange({0, 0, width, height});
}

TEST_CASE("list.list_creates_children_in_view") {
    rows made;
    const auto content = aqr::list(numbers(1000), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    CHECK(content.describe() == "list[]");
    list_layout(content, 100, 50);
    CHECK(made.total_factories() == 5);
    CHECK(content.describe() == "list[row(0), row(1), row(2), row(3), row(4)]");
    CHECK(made.nodes.at(4)->bounds().y == 40);

    content.scroll_to(105);
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == "list[row(10), row(11), row(12), row(13), row(14), row(15)]");
    CHECK(made.nodes.at(0)->unmounts == 1);
    CHECK(made.nodes.at(10)->bounds().y == -5);
    CHECK(made.total_factories() == 11);

    content.scroll_to(0);
    content.arrange({0, 0, 100, 50});
    CHECK(made.factories.at(0) == 2);
}

TEST_CASE("list.list_spacing_and_scroll_range") {
    rows made;
    const auto content = aqr::list(numbers(10), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50}).spacing(5);
    list_layout(content, 100, 50);
    CHECK(content.describe() == "list[row(0), row(1), row(2), row(3)]");
    CHECK(made.nodes.at(1)->bounds().y == 15);
    content.scroll_to(1000);
    content.arrange({0, 0, 100, 50});
    CHECK(content.offset() == 95);
    CHECK(content.describe() == "list[row(6), row(7), row(8), row(9)]");
}

TEST_CASE("list.list_variable_heights") {
    rows made;
    made.height = [](int value) { return value % 2 == 0 ? 10.0f : 30.0f; };
    const auto content =
        aqr::list(numbers(100), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50}).estimated_item_height(20);
    list_layout(content, 100, 50);
    CHECK(content.describe() == "list[row(0), row(1), row(2)]");
    CHECK(made.nodes.at(2)->bounds().y == 40);

    content.scroll_to(10'000);
    content.arrange({0, 0, 100, 50});
    CHECK(made.nodes.contains(99));
    CHECK(made.nodes.at(99)->bounds().y + made.nodes.at(99)->bounds().height == 50);

    content.scroll_to(0);
    content.arrange({0, 0, 100, 50});
    made.nodes.at(0)->resize(25);
    content.arrange({0, 0, 100, 50});
    CHECK(made.nodes.at(1)->bounds().y == 25);
    CHECK(content.describe() == "list[row(0), row(1)]");
}

TEST_CASE("list.list_estimate_from_measured_items") {
    rows made;
    made.height = [](int) { return 25.0f; };
    const auto content = aqr::list(numbers(100), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    list_layout(content, 100, 50);
    CHECK(content.describe() == "list[row(0), row(1)]");
    content.scroll_to(10'000);
    content.arrange({0, 0, 100, 50});
    CHECK(content.offset() == 2450);
    CHECK(content.describe() == "list[row(98), row(99)]");
}

TEST_CASE("list.list_keeps_children_and_anchor") {
    rows made;
    aqr::signal values = numbers(100);
    const auto content = aqr::list(values, [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    list_layout(content, 100, 50);
    content.scroll_to(200);
    content.arrange({0, 0, 100, 50});
    const auto first = made.nodes.at(20);

    values.update([](auto& items) { items.insert(items.begin(), {-1, -2, -3}); });
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.offset() == 230);
    CHECK(made.nodes.at(20) == first);
    CHECK(first->unmounts == 0);
    CHECK(made.factories.at(20) == 1);
    CHECK(first->bounds().y == 0);
    CHECK(!made.factories.contains(-1));

    values.update([](auto& items) { std::erase(items, 21); });
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(made.nodes.at(21)->unmounts == 1);
    CHECK(content.describe() == "list[row(20), row(22), row(23), row(24), row(25)]");

    content.scroll_to(0);
    content.arrange({0, 0, 100, 50});
    values.update([](auto& items) { items.insert(items.begin(), -4); });
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.offset() == 0);
    CHECK(content.describe() == "list[row(-4), row(-1), row(-2), row(-3), row(0)]");
}

TEST_CASE("list.list_item_values") {
    struct entry {
        int id;
        std::string text;

        bool operator==(const entry&) const = default;
    };
    aqr::signal values = std::vector<entry>{{1, "First"}, {2, "Second"}};
    int factories = 0;
    const auto content = aqr::list(values, [](const entry& value) { return value.id; }, [&](aqr::signal<entry> item) {
                             ++factories;
                             return aqr::label([item] { return item().text; }); }).size(aqr::size{100, 100});
    list_layout(content, 100, 100);
    values.set({{1, "Changed"}, {2, "Second"}});
    aqr::flush_updates();
    CHECK(factories == 2);
    CHECK(content.describe() == "list[label(\"Changed\"), label(\"Second\")]");
}

TEST_CASE("list.list_model_and_scroll_to_index") {
    rows made;
    aqr::list_model<int> model(numbers(500'000));
    const auto content = aqr::list(model, made.factory()).size(aqr::size{100, 50});
    list_layout(content, 100, 50);
    CHECK(made.total_factories() == 5);
    content.scroll_to_index(250'000);
    content.arrange({0, 0, 100, 50});
    CHECK(content.offset() == 2'500'000);
    CHECK(content.describe() == "list[row(250000), row(250001), row(250002), row(250003), row(250004)]");
    CHECK(made.total_factories() == 10);

    model.set(250'001, 7);
    aqr::flush_updates();
    CHECK(made.total_factories() == 10);
    content.scroll_to_index(model.size() + 10);
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == "list[row(499995), row(499996), row(499997), row(499998), row(499999)]");

    model.push_back(-5);
    content.scroll_to_index(model.size() - 1);
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == "list[row(499996), row(499997), row(499998), row(499999), row(-5)]");
}

TEST_CASE("list.list_keeps_focused_child") {
    rows made;
    const auto content = aqr::list(numbers(100), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    list_layout(content, 100, 50);
    const auto focused = made.nodes.at(1);
    focused->focus();
    content.scroll_to(500);
    content.arrange({0, 0, 100, 50});
    CHECK(focused->unmounts == 0);
    CHECK(focused->holds_focus());
    CHECK(content.describe() == "list[row(1), row(50), row(51), row(52), row(53), row(54)]");
    CHECK(made.nodes.at(0)->unmounts == 1);

    made.nodes.at(52)->focus();
    content.arrange({0, 0, 100, 50});
    CHECK(focused->unmounts == 1);
    CHECK(content.describe() == "list[row(50), row(51), row(52), row(53), row(54)]");
}

TEST_CASE("list.list_is_one_tab_stop") {
    rows made;
    const auto before = std::make_shared<row_node>(-1, 10);
    const auto after = std::make_shared<row_node>(-2, 10);
    const auto list = aqr::list(numbers(100), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    const auto root = aqr::column(aqr::element(before), list, aqr::element(after));
    list_layout(root, 100, 70);
    before->focus();

    press(root, aqr::key::tab);
    CHECK(focused_in(root) == made.nodes.at(0));
    press(root, aqr::key::tab);
    CHECK(focused_in(root) == after);
    press(root, aqr::key::tab, {.shift = true});
    CHECK(focused_in(root) == made.nodes.at(0));

    CHECK(press(root, aqr::key::down));
    CHECK(focused_in(root) == made.nodes.at(1));
    root.arrange({0, 0, 100, 70});
    CHECK(press(root, aqr::key::end));
    CHECK(focused_in(root) == made.nodes.at(99));
    root.arrange({0, 0, 100, 70});
    CHECK(list.offset() == 950);
    CHECK(made.nodes.at(99)->bounds().y == 50);
    CHECK(press(root, aqr::key::home));
    CHECK(focused_in(root) == made.nodes.at(0));
    root.arrange({0, 0, 100, 70});
    CHECK(list.offset() == 0);
    CHECK(!press(root, aqr::key::up));
    CHECK(press(root, aqr::key::page_down));
    CHECK(focused_in(root) == made.nodes.at(5));
    root.arrange({0, 0, 100, 70});
    CHECK(list.offset() == 10);
    CHECK(made.nodes.at(0)->unmounts == 1);
    CHECK(made.nodes.at(1)->unmounts == 0);

    press(root, aqr::key::tab);
    CHECK(focused_in(root) == after);
    press(root, aqr::key::tab, {.shift = true});
    CHECK(focused_in(root) == made.nodes.at(5));
}

TEST_CASE("list.list_keys_pass_rows_without_controls") {
    rows made;
    made.control = [](int value) { return value % 3 == 0; };
    const auto before = std::make_shared<row_node>(-1, 10);
    const auto list = aqr::list(numbers(10), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    const auto root = aqr::column(aqr::element(before), list);
    list.scroll_to(10);
    list_layout(root, 100, 60);
    CHECK(list.offset() == 10);
    before->focus();
    press(root, aqr::key::tab);
    CHECK(focused_in(root) == made.nodes.at(3));
    CHECK(press(root, aqr::key::down));
    CHECK(focused_in(root) == made.nodes.at(6));
    CHECK(press(root, aqr::key::end));
    CHECK(focused_in(root) == made.nodes.at(9));
    CHECK(!press(root, aqr::key::down));
    CHECK(press(root, aqr::key::up));
    CHECK(focused_in(root) == made.nodes.at(6));
}

TEST_CASE("list.list_is_a_layout_boundary") {
    rows made;
    const auto outside = std::make_shared<list_counting_node>();
    const auto list = aqr::list(numbers(100), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    const auto root = aqr::column(aqr::element(outside), list);
    list_layout(root, 100, 60);
    const auto updates = aqr::detail::element_access::updates(root);
    const auto generation = updates->layout_generation;
    const int measures = outside->measures;

    list.scroll_to(300);
    CHECK(!updates->needs_layout);
    aqr::detail::element_access::arrange_pending(root);
    CHECK(list.describe() == "list[row(30), row(31), row(32), row(33), row(34)]");
    CHECK(updates->layout_generation == generation);
    CHECK(!updates->needs_layout);

    made.nodes.at(31)->resize(20);
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_arrange);
    const int row_measures = made.nodes.at(30)->measures;
    aqr::detail::element_access::arrange_pending(root);
    CHECK(made.nodes.at(32)->bounds().y == 40);
    CHECK(made.nodes.at(30)->measures == row_measures);
    CHECK(outside->measures == measures);
    CHECK(updates->layout_generation == generation);
}

TEST_CASE("list.list_hit_testing") {
    rows made;
    const auto content = aqr::list(numbers(100), [](int value) { return value; }, made.factory()).size(aqr::size{100, 50});
    list_layout(content, 100, 50);
    content.scroll_to(15);
    content.arrange({0, 0, 100, 50});
    CHECK(content.hit_test({5, 2}) == made.nodes.at(1));
    CHECK(content.hit_test({5, 46}) == made.nodes.at(6));
}

TEST_CASE("list.height_index_against_vector") {
    std::mt19937 random(7);
    std::vector<float> expected;
    aqr::detail::height_index heights;
    const auto height_of = [&] { return static_cast<float>(random() % 4 * 10); };

    for (int index = 0; index < 3000; ++index) {
        expected.push_back(height_of());
    }

    heights.assign(expected, 2);
    const auto check = [&] {
        bool same = heights.size() == expected.size();
        double top = 0;

        for (std::size_t index = 0; same && index < expected.size(); index += 37) {
            top = std::accumulate(expected.begin(), expected.begin() + static_cast<std::ptrdiff_t>(index), 0.0) + 2.0 * static_cast<double>(index);
            same = heights.height(index) == expected[index] && heights.position(index) == top;

            if (same && expected[index] > 0) {
                same = heights.index_at(top + 1) == index;
            }
        }

        const double total = std::accumulate(expected.begin(), expected.end(), 0.0) + 2.0 * static_cast<double>(expected.size()) - 2;
        return same && (expected.empty() || heights.total() == total);
    };
    CHECK(check());

    for (int step = 0; step < 4000; ++step) {
        const auto index = expected.empty() ? 0 : random() % expected.size();
        switch (random() % 4) {
        case 0: {
            const auto place = random() % (expected.size() + 1);
            const float height = height_of();
            expected.insert(expected.begin() + static_cast<std::ptrdiff_t>(place), height);
            heights.insert(place, height);
            break;
        }
        case 1:
            if (expected.empty()) {
                break;
            }

            expected.erase(expected.begin() + static_cast<std::ptrdiff_t>(index));
            heights.erase(index);
            break;
        case 2:
            if (expected.empty()) {
                break;
            }

            expected[index] = height_of();
            heights.set(index, expected[index]);
            break;
        default:
            heights.set_spacing(2);
            break;
        }
    }

    CHECK(check());
    while (!expected.empty()) {
        expected.pop_back();
        heights.erase(expected.size());
    }
    CHECK(heights.size() == 0);
    CHECK(heights.total() == 0);
    CHECK(heights.index_at(10) == 0);
    heights.insert(0, 5);
    CHECK(heights.total() == 5);
    CHECK(heights.position(1) == 7);
}

TEST_CASE("list.list_follows_model_changes") {
    rows made;
    made.height = [](int value) { return value % 2 == 0 ? 10.0f : 20.0f; };
    aqr::list_model<int> model(numbers(100));
    const auto content = aqr::list(model, made.factory()).size(aqr::size{100, 50}).estimated_item_height(15);
    list_layout(content, 100, 50);
    CHECK(content.describe() == "list[row(0), row(1), row(2), row(3)]");
    const auto first = made.nodes.at(0);

    model.move(99, 0);
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == "list[row(99), row(0), row(1)]");
    CHECK(made.nodes.at(0) == first);
    CHECK(first->unmounts == 0);
    CHECK(first->bounds().y == 20);
    CHECK(made.nodes.at(1)->bounds().y == 30);

    model.move(0, 50);
    model.erase(0);
    model.insert(1, 200);
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(first->unmounts == 1);
    CHECK(content.describe() == "list[row(1), row(200), row(2), row(3)]");
    CHECK(made.nodes.at(200)->bounds().y == 20);
    CHECK(made.nodes.at(2)->bounds().y == 30);

    content.scroll_to(1000);
    content.arrange({0, 0, 100, 50});
    const float offset = content.offset();
    const auto describe = content.describe();
    CHECK(describe == "list[row(65), row(66), row(67), row(68)]");
    const auto top = made.nodes.at(65);
    model.insert(0, 300);
    model.insert(0, 301);
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == describe);
    CHECK(content.offset() == offset + 30);
    CHECK(top->unmounts == 0);
}

TEST_CASE("list.list_after_many_model_changes") {
    rows made;
    aqr::list_model<int> model(numbers(10));
    const auto content = aqr::list(model, made.factory()).size(aqr::size{100, 50});
    list_layout(content, 100, 50);
    const auto first = made.nodes.at(0);

    for (int value = 0; value < 300; ++value) {
        model.push_back(1000 + value);
    }

    model.move(0, 1);
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == "list[row(1), row(0), row(2), row(3), row(4)]");
    CHECK(made.nodes.at(0) == first);
    CHECK(first->unmounts == 0);
    model.clear();
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == "list[]");
    CHECK(first->unmounts == 1);
    model.push_back(5);
    aqr::flush_updates();
    content.arrange({0, 0, 100, 50});
    CHECK(content.describe() == "list[row(5)]");
}

TEST_CASE("list.list_duplicate_keys") {
    rows made;
    const auto content = aqr::list(std::vector{1, 1}, [](int value) { return value; }, made.factory());
    CHECK_ABORTS(content.measure(1));
}
